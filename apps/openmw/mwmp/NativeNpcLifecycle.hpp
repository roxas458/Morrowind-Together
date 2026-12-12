#pragma once
#include "NativeNpcTransform.hpp"
#include <components/openmw-mp/NpcLifecycle.hpp>
#include "../mwbase/environment.hpp"
#include "../mwworld/worldmodel.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/esmstore.hpp"

namespace mwmp
{
    class NativeNpcLifecycle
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
            auto ptr = MWBase::Environment::get().getWorldModel()->getPtr(replica.local);
            if (ptr.isEmpty() || ptr.mRef != replica.identity || !ptr.isInCell()
                || ptr.getCellRef().getCount() <= 0 || ptr.getCellRef().hasContentFile()
                || !ptr.getCellRef().getRefId().is<ESM::StringRefId>()
                || canonicalCellId(ptr.getCellRef().getRefId().getRefIdString()) != canonicalCellId(replica.base))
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
            mReplicas.clear();
            mOwner = {};
            mCell = {};
        }
        // A new remote exterior cell does not call update() for generated
        // interior replicas. Remove the old registry on every location change.
        void clearOutsideCell(MWBase::World& world, const PlayerCell& cell)
        {
            if (!mReplicas.empty() && mCell != cell) clear(world);
        }
        template<class Visitor>
        void update(MWBase::World& world, const MWWorld::Ptr& player, RemotePlayerId owner,
            const NpcBatch& batch, Visitor&& visitor)
        {
            if (player.isEmpty() || !player.isInCell() || batch.cell.kind != CellKind::Interior
                || captureCell(*player.getCell()->getCell()) != batch.cell)
            {
                clear(world);
                return;
            }
            if (mOwner != owner || mCell != batch.cell)
            {
                clear(world);
                mOwner = owner;
                mCell = batch.cell;
            }
            for (auto it = mReplicas.begin(); it != mReplicas.end();)
            {
                if (removeGeneratedReplica(batch, it->first, it->second.base))
                {
                    remove(world, it->second);
                    it = mReplicas.erase(it);
                }
                else if (resolve(it->second).isEmpty()) it = mReplicas.erase(it);
                else ++it;
            }
            for (const auto& actor : batch.actors)
            {
                if (actor.contentFile != -1 || !npcPositionInCell(batch.cell, actor.position)) continue;
                auto it = mReplicas.find(actor.reference);
                if (it == mReplicas.end())
                {
                    if (mReplicas.size() >= maxNpcStates) continue;
                    bool conflict = false;
                    player.getCell()->forEach([&](const MWWorld::Ptr& ptr) {
                        if (ptr == player || ptr.getRefData().getMtRemotePlayer() || ptr.getCellRef().hasContentFile() || ptr.getCellRef().getCount() <= 0
                            || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                            || !ptr.getCellRef().getRefId().is<ESM::StringRefId>()
                            || canonicalCellId(ptr.getCellRef().getRefId().getRefIdString()) != canonicalCellId(actor.baseId))
                            return true;
                        for (const auto& [id, replica] : mReplicas)
                            if (replica.identity == ptr.mRef) return true;
                        conflict = true;
                        return false;
                    });
                    if (conflict) continue;
                    const auto id = ESM::RefId::stringRefId(actor.baseId);
                    if (id == ESM::RefId::stringRefId("player")) continue;
                    const auto type = world.getStore().find(id);
                    if (type != ESM::REC_NPC_ && type != ESM::REC_CREA) continue;
                    MWWorld::ManualRef source(world.getStore(), id, 1);
                    if (!source.getPtr().getClass().getScript(source.getPtr()).empty()) continue;
                    ESM::Position pos{};
                    for (unsigned i = 0; i < 3; ++i)
                    {
                        pos.pos[i] = actor.position[i];
                        pos.rot[i] = actor.rotation[i];
                    }
                    const auto ptr = world.placeObject(source.getPtr(), player.getCell(), pos);
                    if (ptr.isEmpty() || ptr.getCellRef().hasContentFile()) continue;
                    ptr.getRefData().setMtObjectReplica(true); // transient, never a native save record
                    MWBase::Environment::get().getWorldModel()->registerPtr(ptr);
                    it = mReplicas.emplace(actor.reference, Replica{ptr.getCellRef().getRefNum(), actor.baseId, ptr.mRef}).first;
                }
                const auto ptr = resolve(it->second);
                if (!ptr.isEmpty()) visitor(ptr, actor);
            }
        }
        std::size_t count() const { return mReplicas.size(); }
    };
}
