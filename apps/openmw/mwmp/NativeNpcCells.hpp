#pragma once
#include "NativeNpcTransform.hpp"
#include <map>

namespace mwmp
{
    inline std::map<PlayerCell, MWWorld::CellStore*> activeNpcCells(const MWWorld::Ptr& player,
        const MWWorld::Scene& scene)
    {
        std::map<PlayerCell, MWWorld::CellStore*> cells;
        if (player.isEmpty() || !player.isInCell()) return cells;
        const auto center = captureCell(*player.getCell()->getCell());
        if (!npcCellInScope(center, center)) return cells;
        cells.emplace(center, player.getCell());
        for (auto* store : scene.getActiveCells())
        {
            if (!store) continue;
            const auto cell = captureCell(*store->getCell());
            if (npcCellInScope(center, cell)) cells.emplace(cell, store);
        }
        return cells;
    }

    template<class SourceLookup>
    void migrateNativeNpcs(MWBase::World& world, const MWWorld::Ptr& player,
        const std::map<PlayerCell, MWWorld::CellStore*>& cells, const NpcBatch& destination,
        SourceLookup&& sourceLookup)
    {
        if (destination.cell.kind != CellKind::Exterior) return;
        const auto dst = cells.find(destination.cell);
        if (dst == cells.end()) return;
        for (const auto& actor : destination.actors)
        {
            if (actor.contentFile < 0 || !npcPositionInCell(destination.cell, actor.position)) continue;
            MWWorld::Ptr match;
            const NpcBatch* source = nullptr;
            unsigned matches = 0;
            for (const auto& [cell, store] : cells)
            {
                store->forEach([&](const MWWorld::Ptr& ptr) {
                    if (ptr == player || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                        || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
                    const auto ref = ptr.getCellRef().getRefNum();
                    const auto base = ptr.getCellRef().getRefId();
                    if (ref.mContentFile != actor.contentFile || ref.mIndex != actor.reference) return true;
                    ++matches;
                    if (cell != destination.cell && base.is<ESM::StringRefId>()
                        && canonicalCellId(base.getRefIdString()) == canonicalCellId(actor.baseId))
                    {
                        const auto* batch = sourceLookup(cell);
                        if (batch && canMigrateNpc(*batch, destination, actor))
                        {
                            match = ptr;
                            source = batch;
                        }
                    }
                    return true;
                });
            }
            if (matches != 1 || match.isEmpty() || !source) continue;
            // Native move preserves the existing static reference. No new object or cell load.
            auto moved = world.moveObject(match, dst->second,
                osg::Vec3f(actor.position[0], actor.position[1], actor.position[2]), true);
            if (!moved.isEmpty())
                world.rotateObject(moved, osg::Vec3f(actor.rotation[0], actor.rotation[1], actor.rotation[2]));
        }
    }
}
