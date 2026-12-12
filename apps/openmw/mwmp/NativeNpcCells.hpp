#pragma once
#include "NativeNpcTransform.hpp"
#include <components/openmw-mp/NpcStability.hpp>
#include <map>
#include <set>
#include <utility>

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
        const NpcCellClaims& claims, SourceLookup&& sourceLookup)
    {
        if (destination.cell.kind != CellKind::Exterior) return;
        const auto dst = cells.find(destination.cell);
        if (dst == cells.end()) return;
        // Without a complete neighboring source snapshot migration cannot be authorized.
        // Select possible destinations first, but still scan all loaded cells for duplicate
        // identities when a migration is possible.
        bool possibleSource = false;
        for (const auto& [sourceCell, store] : cells)
        {
            if (sourceCell == destination.cell || sourceCell.kind != CellKind::Exterior
                || !npcCellInScope(sourceCell, destination.cell)) continue;
            const auto* source = sourceLookup(sourceCell);
            if (source && source->complete) { possibleSource = true; break; }
        }
        if (!possibleSource) return;
        RequestedStaticRefs requested;
        for (const auto& actor : destination.actors)
            if (actor.contentFile >= 0 && !claims.ambiguous(actor)
                && npcPositionInCell(destination.cell, actor.position))
                requested.add(actor.contentFile, actor.reference);
        if (requested.empty()) return;
        // In the usual case every actor is already in its destination cell.
        // Do not scan up to nine cells for every batch on every correction pass.
        std::set<StaticNpcKey> present;
        dst->second->forEach([&](const MWWorld::Ptr& ptr) {
            if (ptr == player || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
            const auto ref = ptr.getCellRef().getRefNum();
            if (ref.hasContentFile() && requested.contains(ref.mContentFile, ref.mIndex))
                present.emplace(ref.mContentFile, ref.mIndex);
            return true;
        });
        RequestedStaticRefs missing;
        for (const auto& actor : destination.actors)
            if (requested.contains(actor.contentFile, actor.reference) && !present.contains(staticNpcKey(actor)))
                missing.add(actor.contentFile, actor.reference);
        if (missing.empty()) return;
        // Only missing identities need the full duplicate-safe scan. Never
        // retain a native pointer between frames or move an already present actor.
        requested = std::move(missing);
        struct Candidate { MWWorld::Ptr ptr; PlayerCell cell; unsigned count = 0; };
        std::map<StaticNpcKey, Candidate> index;
        for (const auto& [cell, store] : cells)
            store->forEach([&](const MWWorld::Ptr& ptr) {
                if (ptr == player || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                    || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
                const auto ref = ptr.getCellRef().getRefNum();
                if (ref.hasContentFile() && requested.contains(ref.mContentFile, ref.mIndex))
                {
                    auto& candidate = index[{ref.mContentFile, ref.mIndex}];
                    if (++candidate.count == 1) { candidate.ptr = ptr; candidate.cell = cell; }
                }
                return true;
            });
        for (const auto& actor : destination.actors)
        {
            if (actor.contentFile < 0 || claims.ambiguous(actor)
                || !npcPositionInCell(destination.cell, actor.position)) continue;
            const auto found = index.find(staticNpcKey(actor));
            if (found == index.end() || found->second.count != 1
                || found->second.cell == destination.cell) continue;
            const auto match = found->second.ptr;
            const auto base = match.getCellRef().getRefId();
            if (!base.template is<ESM::StringRefId>()
                || canonicalCellId(base.getRefIdString()) != canonicalCellId(actor.baseId)) continue;
            const auto* source = sourceLookup(found->second.cell);
            if (!source || !canMigrateNpc(*source, destination, actor)) continue;
            // Native move preserves the existing static reference. No new object or cell load.
            auto moved = world.moveObject(match, dst->second,
                osg::Vec3f(actor.position[0], actor.position[1], actor.position[2]), true);
            if (!moved.isEmpty())
                world.rotateObject(moved, osg::Vec3f(actor.rotation[0], actor.rotation[1], actor.rotation[2]));
        }
    }
}
