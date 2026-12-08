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

    // Generated IDs are owner-local. Never promote remote replicas into locally published objects.
    class NativeGroundItems
    {
        struct Replica
        {
            ESM::RefNum local;
            std::string base;
            const MWWorld::LiveCellRefBase* identity;
        };
        std::map<std::uint32_t, Replica> mReplicas;
        RemotePlayerId mOwner{};
        PlayerCell mCell;
        MWWorld::Ptr resolve(const Replica& replica) const
        {
            const auto ptr = MWBase::Environment::get().getWorldModel()->getPtr(replica.local);
            if (ptr.isEmpty() || ptr.mRef != replica.identity || !ptr.isInCell()
                || ptr.getCellRef().hasContentFile() || ptr.getCellRef().getCount() <= 0
                || captureCell(*ptr.getCell()->getCell()) != mCell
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
        void clear(MWBase::World& world)
        {
            for (const auto& [id, replica] : mReplicas) remove(world, replica);
            mReplicas.clear(); mOwner = {}; mCell = {};
        }
        unsigned update(MWBase::World& world, const MWWorld::Ptr& player, RemotePlayerId owner, const ObjectBatch& batch, float elapsed)
        {
            if (player.isEmpty() || !player.isInCell() || batch.cell.kind != CellKind::Interior
                || captureCell(*player.getCell()->getCell()) != batch.cell)
            { clear(world); return 0; }
            if (mCell != batch.cell || mOwner != owner)
            { clear(world); mCell = batch.cell; mOwner = owner; }
            for (auto it = mReplicas.begin(); it != mReplicas.end();)
            {
                if (groundReplicaGone(batch, it->first, it->second.base))
                { remove(world, it->second); it = mReplicas.erase(it); }
                else if (resolve(it->second).isEmpty()) it = mReplicas.erase(it);
                else ++it;
            }
            unsigned transforms = 0;
            for (const auto& value : batch.objects)
            {
                if (value.contentFile != -1 || value.kind != ObjectKind::GroundItem
                    || !validObjectState(batch.cell, value)) continue;
                auto it = mReplicas.find(value.reference);
                if (it == mReplicas.end())
                {
                    if (mReplicas.size() >= maxObjectStates) continue;
                    bool conflict = false;
                    player.getCell()->forEach([&](const MWWorld::Ptr& ptr) {
                        if (ptr.getCellRef().hasContentFile() || ptr.getCellRef().getCount() <= 0
                            || canonicalCellId(ptr.getCellRef().getRefId().toString()) != canonicalCellId(value.baseId))
                            return true;
                        for (const auto& [id, replica] : mReplicas)
                            if (replica.identity == ptr.mRef) return true;
                        conflict = true; return false;
                    });
                    if (conflict) continue;
                    const auto id = ESM::RefId::stringRefId(value.baseId);
                    if (!simpleContainerRecord(id)) continue;
                    MWWorld::ManualRef source(world.getStore(), id, static_cast<int>(value.count));
                    ESM::Position pos{};
                    for (unsigned i = 0; i < 3; ++i) { pos.pos[i] = value.position[i]; pos.rot[i] = value.rotation[i]; }
                    const auto ptr = world.placeObject(source.getPtr(), player.getCell(), pos);
                    if (ptr.isEmpty() || ptr.getCellRef().hasContentFile()) continue;
                    MWBase::Environment::get().getWorldModel()->registerPtr(ptr);
                    it = mReplicas.emplace(value.reference, Replica{ptr.getCellRef().getRefNum(), value.baseId, ptr.mRef}).first;
                }
                const auto ptr = resolve(it->second);
                if (!ptr.isEmpty() && ptr.getCellRef().getCount() != static_cast<int>(value.count))
                    ptr.getCellRef().setCount(static_cast<int>(value.count));
                if (!ptr.isEmpty() && applyNativeObjectTransform(world, ptr, batch.cell, value, elapsed, true))
                    ++transforms;
            }
            return transforms;
        }
        std::size_t count() const { return mReplicas.size(); }
    };
}
