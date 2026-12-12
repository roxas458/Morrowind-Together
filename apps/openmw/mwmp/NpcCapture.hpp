#pragma once
#include "PlayerCellCapture.hpp"
#include "PlayerMotionCapture.hpp"
#include "NativeNpcStatistics.hpp"
#include "NativeNpcCombat.hpp"
#include <components/openmw-mp/NpcSnapshot.hpp>
#include <components/openmw-mp/NpcTransform.hpp>
#include "../mwbase/world.hpp"
#include "../mwworld/refdata.hpp"
#include "../mwworld/class.hpp"
#include <set>

namespace mwmp
{
    // Capture loaded ESM3 actors and eligible generated actors in interiors.
    inline std::vector<NpcState> captureNpcs(MWBase::World& world, const MWWorld::Ptr& player, MWWorld::CellStore* store, bool& complete, RemotePlayerId localId = 0)
    {
        complete = false;
        std::vector<NpcState> actors;
        if (player.isEmpty() || !player.isInCell() || !store) return actors;
        std::set<std::pair<std::int32_t, std::uint32_t>> ids;
        bool truncated = false;
        const bool interior = !store->isExterior();
        const auto cell = captureCell(*store->getCell());
        const bool visited = store->forEach([&](const MWWorld::Ptr& ptr) {
            if (ptr == player || ptr.getRefData().getMtRemotePlayer() || ptr.getRefData().isMtObjectReplica() || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
            const auto ref = ptr.getCellRef().getRefNum();
            const auto id = ptr.getCellRef().getRefId();
            if (!ref.mIndex || !id.is<ESM::StringRefId>()) { truncated = true; return true; }
            if (!ref.hasContentFile() && (!interior || ref.mContentFile != -1
                || !ptr.getClass().getScript(ptr).empty()))
            {
                // Unsupported generated actors still belong to this cell. Do not
                // advertise a complete roster or allow an idle-cell handoff over them.
                truncated = true;
                return true;
            }
            // Once the bounded payload is full, avoid expensive animation/statistics capture.
            if (actors.size() >= maxNpcStates) { truncated = true; return true; }
            const auto base = id.getRefIdString();
            if (base.empty() || base.size() > 128 || ref.mContentFile >= 1000
                || !ids.emplace(ref.mContentFile, ref.mIndex).second) { truncated = true; return true; }
            const auto& pos = ptr.getRefData().getPosition();
            const auto* animation = world.getAnimation(ptr);
            const auto motion = captureMotion(animation);
            NpcState actor{ref.mContentFile, ref.mIndex, std::string(base),
                {pos.pos[0], pos.pos[1], pos.pos[2]}, {pos.rot[0], pos.rot[1], pos.rot[2]},
                motion.group, motion.speed, captureNpcStatistics(ptr), captureNpcCombat(ptr, animation)};
            actor.grounded = groundMotion(actor.motion) && !actor.statistics.dead && world.isOnGround(ptr)
                && !world.isSwimming(ptr) && !world.isFlying(ptr);
            // Only observe the current native AI package. Never infer a
            // target from proximity or execute an AI action from a snapshot.
            if (actor.combat.engaged && actor.statistics.present && !actor.statistics.dead)
            {
                MWWorld::Ptr target;
                if (ptr.getClass().getCreatureStats(ptr).getAiSequence().getCombatTarget(target)
                    && target == player && target.isInCell()
                    && npcCellInScope(cell, captureCell(*target.getCell()->getCell())))
                    actor.targetPlayer = localId;
            }
            if (!validNpcState(actor) || !npcPositionInCell(cell, actor.position))
            {
                truncated = true;
                return true;
            }
            actors.push_back(std::move(actor));
            return true;
        });
        std::sort(actors.begin(), actors.end(), [](const auto& a, const auto& b) {
            return std::tie(a.contentFile, a.reference) < std::tie(b.contentFile, b.reference);
        });
        complete = visited && !truncated;
        return actors;
    }
}
