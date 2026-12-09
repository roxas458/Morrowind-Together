#pragma once
#include <algorithm>
#include "NativeObjectTransform.hpp"
#include <components/openmw-mp/GroundItemSync.hpp>
#include <components/openmw-mp/ObjectLifecycle.hpp>
#include "../mwbase/world.hpp"
#include "../mwworld/worldmodel.hpp"

namespace mwmp
{
    inline bool applyStaticGroundItem(MWBase::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const ObjectState& target)
    {
        if (target.kind != ObjectKind::GroundItem || target.contentFile < 0 || !validObjectState(cell, target)) return false;
        const auto local = captureObjectState(ptr, cell);
        if (!local || !staticGroundCountAllowed(*local, target) || local->count == target.count) return false;
        if (!target.count) world.deleteObject(ptr);
        else ptr.getCellRef().setCount(static_cast<int>(target.count));
        return true;
    }

    // One registry across all loaded cells. Owner + reference, not base ID, identifies a replica.
    struct ObjectLifecycleCounts
    {
        unsigned spawned = 0, despawned = 0, transforms = 0, conflicts = 0;
    };

    class NativeGroundItems
    {
        struct Replica
        {
            ESM::RefNum local;
            std::string base;
            ObjectKind kind;
            PlayerCell cell;
            const MWWorld::LiveCellRefBase* identity;
        };
        std::map<GeneratedObjectKey, Replica> mReplicas;

        MWWorld::Ptr resolve(const Replica& replica) const
        {
            const auto ptr = MWBase::Environment::get().getWorldModel()->getPtr(replica.local);
            if (ptr.isEmpty() || ptr.mRef != replica.identity || !ptr.isInCell()
                || ptr.getCellRef().hasContentFile() || ptr.getCellRef().getCount() <= 0
                || canonicalCellId(ptr.getCellRef().getRefId().toString()) != canonicalCellId(replica.base))
                return {};
            return ptr;
        }
        bool remove(MWBase::World& world, const Replica& replica)
        {
            const auto ptr = resolve(replica);
            if (ptr.isEmpty()) return false;
            world.deleteObject(ptr);
            return true;
        }
    public:
        bool isReplica(const MWWorld::Ptr& ptr) const
        {
            if (ptr.isEmpty() || ptr.getCellRef().hasContentFile()) return false;
            for (const auto& [key, replica] : mReplicas)
                if (replica.identity == ptr.mRef && replica.local == ptr.getCellRef().getRefNum()) return true;
            return false;
        }

        void clear(MWBase::World& world)
        {
            for (const auto& [key, replica] : mReplicas) remove(world, replica);
            mReplicas.clear();
        }

        template<class Keep>
        unsigned prune(MWBase::World& world, Keep&& keep)
        {
            unsigned removed = 0;
            for (auto it = mReplicas.begin(); it != mReplicas.end();)
            {
                if (!keep(it->first.first, it->second.cell))
                {
                    removed += remove(world, it->second);
                    it = mReplicas.erase(it);
                }
                else ++it;
            }
            return removed;
        }

        ObjectLifecycleCounts update(MWBase::World& world, MWWorld::CellStore* store,
            RemotePlayerId owner, const ObjectBatch& batch, const GeneratedObjectClaims& claims, float elapsed)
        {
            ObjectLifecycleCounts result;
            if (!store || captureCell(*store->getCell()) != batch.cell || !validObjectBatch(batch))
                return result;

            for (auto it = mReplicas.begin(); it != mReplicas.end();)
            {
                const auto& replica = it->second;
                if (it->first.first != owner || replica.cell != batch.cell) { ++it; continue; }
                if (claims.ambiguous(owner, it->first.second)) { ++result.conflicts; ++it; continue; }
                if (generatedObjectGone(batch, it->first.second, replica.kind, replica.base))
                {
                    result.despawned += remove(world, replica);
                    it = mReplicas.erase(it);
                }
                else if (resolve(replica).isEmpty()) it = mReplicas.erase(it);
                else ++it;
            }

            // Existing replicas need no conflict scan. Before any new replica is
            // placed, collect conflicts once for the current batch, as before.
            const bool needsSpawn = std::any_of(batch.objects.begin(), batch.objects.end(), [&](const auto& value) {
                return value.contentFile == -1 && supportsGeneratedObject(value.kind)
                    && !claims.ambiguous(owner, value.reference)
                    && !mReplicas.contains({owner, value.reference});
            });
            std::set<std::string> conflictingBases;
            if (needsSpawn && !store->forEach([&](const MWWorld::Ptr& ptr) {
                if (!ptr.getCellRef().hasContentFile() && ptr.getCellRef().getCount() > 0 && !isReplica(ptr))
                    conflictingBases.insert(canonicalCellId(ptr.getCellRef().getRefId().toString()));
                return true;
            })) return result;

            for (const auto& value : batch.objects)
            {
                if (value.contentFile != -1 || !supportsGeneratedObject(value.kind)) continue;
                if (claims.ambiguous(owner, value.reference)) { ++result.conflicts; continue; }
                const GeneratedObjectKey key{owner, value.reference};
                auto it = mReplicas.find(key);
                if (it != mReplicas.end() && it->second.cell != batch.cell)
                {
                    // Wait for explicit source despawn (or source lease expiry). Never create a second copy.
                    ++result.conflicts; continue;
                }
                if (it == mReplicas.end())
                {
                    if (mReplicas.size() >= 9 * maxObjectStates) continue;
                    if (conflictingBases.contains(canonicalCellId(value.baseId))) { ++result.conflicts; continue; }
                    const auto id = ESM::RefId::stringRefId(value.baseId);
                    if (value.kind == ObjectKind::GroundItem)
                    {
                        if (!simpleContainerRecord(id)) continue;
                    }
                    else if (world.getStore().findStatic(id) != ESM::REC_ACTI) continue;

                    MWWorld::ManualRef source(world.getStore(), id, static_cast<int>(value.count));
                    if (value.kind == ObjectKind::Activator && !eligibleGeneratedActivator(source.getPtr())) continue;
                    ESM::Position pos{};
                    for (unsigned i = 0; i < 3; ++i) { pos.pos[i] = value.position[i]; pos.rot[i] = value.rotation[i]; }
                    const auto ptr = world.placeObject(source.getPtr(), store, pos);
                    if (ptr.isEmpty() || ptr.getCellRef().hasContentFile()) continue;
                    MWBase::Environment::get().getWorldModel()->registerPtr(ptr);
                    if (!ptr.isInCell() || captureCell(*ptr.getCell()->getCell()) != batch.cell)
                    { world.deleteObject(ptr); continue; }
                    it = mReplicas.emplace(key, Replica{ptr.getCellRef().getRefNum(), value.baseId,
                        value.kind, batch.cell, ptr.mRef}).first;
                    ++result.spawned;
                }
                const auto ptr = resolve(it->second);
                if (ptr.isEmpty() || captureCell(*ptr.getCell()->getCell()) != batch.cell
                    || it->second.kind != value.kind || canonicalCellId(it->second.base) != canonicalCellId(value.baseId)) continue;
                if (value.kind == ObjectKind::GroundItem && ptr.getCellRef().getCount() != static_cast<int>(value.count))
                    ptr.getCellRef().setCount(static_cast<int>(value.count));
                if (applyNativeObjectTransform(world, ptr, batch.cell, value, elapsed, true)) ++result.transforms;
            }
            return result;
        }
        std::size_t count() const { return mReplicas.size(); }
    };
}
