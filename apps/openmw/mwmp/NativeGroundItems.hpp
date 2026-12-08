#pragma once
#include "NativeObjectTransform.hpp"
#include <components/openmw-mp/GroundItemSync.hpp>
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

    // Generated IDs are owner-local; replicas are never published as local objects.
    class NativeGroundItems
    {
        using Key = std::pair<RemotePlayerId, std::uint32_t>;
        struct Replica
        {
            ESM::RefNum local;
            std::string base;
            const MWWorld::LiveCellRefBase* identity;
            PlayerCell cell;
        };
        std::map<Key, Replica> mReplicas;
        MWWorld::Ptr resolve(const Replica& replica) const
        {
            const auto ptr = MWBase::Environment::get().getWorldModel()->getPtr(replica.local);
            if (ptr.isEmpty() || ptr.mRef != replica.identity || !ptr.isInCell()
                || ptr.getCellRef().hasContentFile() || ptr.getCellRef().getCount() <= 0
                || canonicalCellId(ptr.getCellRef().getRefId().toString()) != canonicalCellId(replica.base))
                return {};
            return ptr;
        }
        void remove(MWBase::World& world, const Replica& replica)
        {
            const auto ptr = resolve(replica);
            if (!ptr.isEmpty()) world.deleteObject(ptr);
        }
    public:
        bool isReplica(const MWWorld::Ptr& ptr) const
        {
            if (ptr.isEmpty()) return false;
            for (const auto& [key, replica] : mReplicas)
                if (replica.identity == ptr.mRef && replica.local == ptr.getCellRef().getRefNum()) return true;
            return false;
        }
        void clear(MWBase::World& world)
        {
            for (const auto& [key, replica] : mReplicas) remove(world, replica);
            mReplicas.clear();
        }
        template<class Keep> void prune(MWBase::World& world, Keep&& keep)
        {
            for (auto it = mReplicas.begin(); it != mReplicas.end();)
            {
                if (!keep(it->first.first, it->second.cell))
                {
                    remove(world, it->second);
                    it = mReplicas.erase(it);
                }
                else if (resolve(it->second).isEmpty()) it = mReplicas.erase(it);
                else ++it;
            }
        }
        void reconcileMissing(MWBase::World& world, RemotePlayerId owner, const ObjectBatch& batch)
        {
            if (!validObjectBatch(batch)) return;
            for (auto it = mReplicas.begin(); it != mReplicas.end();)
            {
                if (it->first.first == owner && it->second.cell == batch.cell
                    && groundReplicaGone(batch, it->first.second, it->second.base))
                {
                    remove(world, it->second);
                    it = mReplicas.erase(it);
                }
                else ++it;
            }
        }
        unsigned update(MWBase::World& world, MWWorld::CellStore* store, RemotePlayerId owner,
            const ObjectBatch& batch, const GroundItemClaims& claims, float elapsed)
        {
            if (!store || captureCell(*store->getCell()) != batch.cell || !validObjectBatch(batch)) return 0;
            unsigned transforms = 0;
            for (const auto& value : batch.objects)
            {
                if (value.contentFile != -1 || value.kind != ObjectKind::GroundItem
                    || claims.ambiguous(owner, value.reference)) continue;
                const Key key{owner, value.reference};
                auto it = mReplicas.find(key);
                if (it != mReplicas.end() && (it->second.cell != batch.cell
                    || canonicalCellId(it->second.base) != canonicalCellId(value.baseId))) continue;
                if (it == mReplicas.end())
                {
                    if (mReplicas.size() >= 9 * maxObjectStates) continue;
                    bool conflict = false;
                    store->forEach([&](const MWWorld::Ptr& ptr) {
                        if (ptr.getCellRef().hasContentFile() || ptr.getCellRef().getCount() <= 0
                            || canonicalCellId(ptr.getCellRef().getRefId().toString()) != canonicalCellId(value.baseId)
                            || isReplica(ptr)) return true;
                        conflict = true; return false;
                    });
                    if (conflict) continue;
                    const auto id = ESM::RefId::stringRefId(value.baseId);
                    if (!simpleContainerRecord(id)) continue;
                    MWWorld::ManualRef source(world.getStore(), id, static_cast<int>(value.count));
                    ESM::Position pos{};
                    for (unsigned i = 0; i < 3; ++i) { pos.pos[i] = value.position[i]; pos.rot[i] = value.rotation[i]; }
                    const auto ptr = world.placeObject(source.getPtr(), store, pos);
                    if (ptr.isEmpty() || ptr.getCellRef().hasContentFile()) continue;
                    MWBase::Environment::get().getWorldModel()->registerPtr(ptr);
                    it = mReplicas.emplace(key, Replica{ptr.getCellRef().getRefNum(), value.baseId, ptr.mRef, batch.cell}).first;
                }
                const auto ptr = resolve(it->second);
                if (ptr.isEmpty() || captureCell(*ptr.getCell()->getCell()) != batch.cell) continue;
                if (ptr.getCellRef().getCount() != static_cast<int>(value.count))
                    ptr.getCellRef().setCount(static_cast<int>(value.count));
                if (applyNativeObjectTransform(world, ptr, batch.cell, value, elapsed, true)) ++transforms;
            }
            return transforms;
        }
        std::size_t count() const { return mReplicas.size(); }
    };
}
