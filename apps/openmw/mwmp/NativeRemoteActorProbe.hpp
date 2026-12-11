#pragma once
#include <components/openmw-mp/RemoteActorDirectory.hpp>
#include <components/openmw-mp/FixtureTargetSelection.hpp>
#include <components/openmw-mp/PlayerStatistics.hpp>
#include <vector>
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include <components/openmw-mp/NpcTransform.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/debug/debuglog.hpp>
#include "PlayerCellCapture.hpp"
#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/aicombat.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/worldmodel.hpp"
#include "../mwworld/class.hpp"
#include <map>
#include <string_view>

namespace mwmp
{
    // Validation-only native actor prototype. The usual rendered avatar remains
    // visible; the proxy is a separate native reference, not a second player.
    // Never create one from an untrusted network-provided base ID.
    class NativeRemoteActorProbe
    {
        struct Entry
        {
            ESM::RefNum ref;
            PlayerCell cell;
            PlayerPoseInterpolator pose;
        };
        std::map<RemotePlayerId, Entry> mEntries;
        RemoteActorDirectory<ESM::RefNum> mDirectory;
        std::uint64_t mGeneration = 0;
        RemotePlayerId mSelectedTarget = 0;
        std::string mBase;
        static MWWorld::Ptr resolveRef(ESM::RefNum ref, RemotePlayerId id)
        {
            const auto ptr = MWBase::Environment::get().getWorldModel()->getPtr(ref);
            if (ptr.isEmpty() || !ptr.isInCell() || ptr.getCellRef().hasContentFile()
                || ptr.getType() != ESM::REC_NPC_ || ptr.getRefData().getMtRemotePlayer() != id
                || ptr.getCellRef().getCount() <= 0) return {};
            return ptr;
        }
        void remove(MWBase::World& world, RemotePlayerId id, const Entry& entry)
        {
            const auto ptr = resolveRef(entry.ref, id);
            if (!ptr.isEmpty()) world.deleteObject(ptr);
            mDirectory.erase(id);
        }
    public:
        bool configure(std::string_view base)
        {
            if (!base.starts_with("mt_ci_") || base.size() > 128) return false;
            mBase = base;
            return true;
        }
        bool enabled() const { return !mBase.empty(); }
        void clear(MWBase::World& world)
        {
            for (const auto& [id, entry] : mEntries) remove(world, id, entry);
            mEntries.clear();
            mDirectory.clear();
            mSelectedTarget = 0;
        }
        MWWorld::Ptr resolve(RemotePlayerId id) const
        {
            const auto ref = mDirectory.resolve(mGeneration, id);
            return ref ? resolveRef(*ref, id) : MWWorld::Ptr{};
        }
        template<class Fresh>
        void update(MWBase::World& world, const MWWorld::Ptr& player, std::uint64_t generation,
            const std::map<RemotePlayerId, PlayerSnapshot>& snapshots, float elapsed, Fresh&& fresh,
            const std::map<RemotePlayerId, PlayerStatistics>& statistics)
        {
            if (!enabled()) return;
            if (generation != mGeneration)
            {
                clear(world);
                mGeneration = generation;
                mDirectory.reset(generation);
            }
            if (!generation || player.isEmpty() || !player.isInCell())
            {
                clear(world);
                return;
            }
            const auto cell = captureCell(*player.getCell()->getCell());
            // Native lifecycle first: no exterior migration or cross-cell
            // target mapping until those paths have their own native tests.
            if (cell.kind != CellKind::Interior)
            {
                clear(world);
                return;
            }
            for (auto it = mEntries.begin(); it != mEntries.end();)
            {
                const auto state = snapshots.find(it->first);
                const auto ptr = resolve(it->first);
                if (state == snapshots.end() || !fresh(it->first) || state->second.cell != cell
                    || it->second.cell != cell || ptr.isEmpty() || ptr.getCell() != player.getCell())
                {
                    remove(world, it->first, it->second);
                    it = mEntries.erase(it);
                    Log(Debug::Info) << "MT_NATIVE_ACTOR_PROBE_REMOVED";
                }
                else ++it;
            }
            const auto base = ESM::RefId::stringRefId(mBase);
            const auto* record = world.getStore().get<ESM::NPC>().search(base);
            if (!record || !record->mScript.empty() || !record->mInventory.mList.empty()
                || !record->mSpells.mList.empty()) return;
            for (const auto& [id, state] : snapshots)
            {
                if (!id || !fresh(id) || state.cell != cell || !state.sequence || !npcPositionInCell(cell, state.position))
                    continue;
                bool valid = true;
                for (float angle : state.rotation) valid = valid && std::isfinite(angle) && std::abs(angle) <= 1000.f;
                if (!valid) continue;
                auto it = mEntries.find(id);
                if (it == mEntries.end())
                {
                    if (mEntries.size() >= 8) continue;
                    MWWorld::ManualRef source(world.getStore(), base, 1);
                    source.getPtr().getRefData().setMtRemotePlayer(id);
                    ESM::Position pos{};
                    for (unsigned i = 0; i < 3; ++i)
                    {
                        pos.pos[i] = state.position[i]; pos.rot[i] = state.rotation[i];
                    }
                    const auto ptr = world.placeObject(source.getPtr(), player.getCell(), pos);
                    if (ptr.isEmpty()) continue;
                    if (ptr.getRefData().getMtRemotePlayer() != id || ptr.getCellRef().hasContentFile()
                        || !ptr.isInCell() || ptr.getCell() != player.getCell()
                        || !ptr.getRefData().getBaseNode() || ptr.getRefData().getLuaScripts())
                    {
                        world.deleteObject(ptr);
                        continue;
                    }
                    const auto ref = ptr.getCellRef().getRefNum();
                    if (!mDirectory.bind(generation, id, ref))
                    {
                        world.deleteObject(ptr);
                        continue;
                    }
                    auto& entry = mEntries.emplace(id, Entry{ref, cell, {}}).first->second;
                    entry.pose.reset(state);
                    // Exercise the real native combat-target resolver without
                    // adding an AI package or starting a fight in the test world.
                    const MWMechanics::AiCombat targetProbe(ptr);
                    if (resolve(id) != ptr || mDirectory.playerFor(generation, ref) != id
                        || targetProbe.getTarget() != ptr || !targetProbe.targetIs(ptr))
                    {
                        remove(world, id, entry);
                        mEntries.erase(id);
                        Log(Debug::Warning) << "MT_NATIVE_ACTOR_TARGET_PROBE_FAILED";
                        continue;
                    }
                    Log(Debug::Info) << "MT_NATIVE_ACTOR_PROBE_BOUND";
                    Log(Debug::Info) << "MT_NATIVE_ACTOR_TARGET_PROBE_OK";
                    continue;
                }
                const auto ptr = resolve(id);
                if (ptr.isEmpty()) continue;
                const auto pose = it->second.pose.update(state, elapsed);
                if (!npcPositionInCell(cell, pose.position)) continue;
                const auto& current = ptr.getRefData().getPosition();
                const NetworkPose local{{current.pos[0], current.pos[1], current.pos[2]},
                    {current.rot[0], current.rot[1], current.rot[2]}};
                if (poseDistanceSquared(local, pose) > 0.01f)
                    world.moveObject(ptr, ptr.getCell(), osg::Vec3f(pose.position[0], pose.position[1], pose.position[2]), true);
                if (local.rotation != pose.rotation)
                    world.rotateObject(ptr, osg::Vec3f(pose.rotation[0], pose.rotation[1], pose.rotation[2]));
            }
            // Observe a stable candidate among bound fixture proxies only.
            // This does not start combat or change the native AI package stack.
            std::vector<FixtureTargetCandidate> candidates;
            const auto& origin = player.getRefData().getPosition();
            for (const auto& [id, entry] : mEntries)
            {
                (void)entry;
                const auto state = snapshots.find(id);
                const auto stats = statistics.find(id);
                if (state == snapshots.end() || stats == statistics.end() || !fresh(id)
                    || state->second.cell != cell || stats->second.values.dead || resolve(id).isEmpty()) continue;
                float squared = 0.f;
                for (unsigned i = 0; i < 3; ++i)
                {
                    const float delta = state->second.position[i] - origin.pos[i];
                    squared += delta * delta;
                }
                candidates.push_back({id, squared, true});
            }
            const auto selected = selectFixtureTarget(candidates, mSelectedTarget);
            if (selected != mSelectedTarget)
            {
                mSelectedTarget = selected;
                Log(Debug::Info) << "MT_NATIVE_FIXTURE_TARGET_CHANGED " << selected;
            }
        }
        std::size_t count() const { return mEntries.size(); }
    };
}
