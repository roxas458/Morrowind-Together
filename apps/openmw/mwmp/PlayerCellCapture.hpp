#pragma once
#include <components/openmw-mp/PlayerCell.hpp>
#include "../mwworld/cell.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/scene.hpp"

namespace mwmp
{
    // ESM3 only. Do not equate ESM4 form IDs or generated record IDs to text IDs.
    inline PlayerCell captureCell(const MWWorld::Cell& cell)
    {
        if (cell.isExterior())
        {
            if (!cell.getId().is<ESM::ESM3ExteriorCellRefId>()) return {};
            const auto world = cell.getWorldSpace();
            if (!world.is<ESM::StringRefId>()) return {};
            return PlayerCell::exterior(world.getRefIdString(), cell.getGridX(), cell.getGridY());
        }
        if (!cell.getId().is<ESM::StringRefId>()) return {};
        return PlayerCell::interior(cell.getId().getRefIdString());
    }

    inline CellVisibility captureVisibility(const MWWorld::Ptr& player, const MWWorld::Scene& scene)
    {
        CellVisibility result;
        if (player.isEmpty() || !player.isInCell()) return result;
        result.local = captureCell(*player.getCell()->getCell());
        if (!validCell(result.local)) return {};
        if (result.local.kind == CellKind::Exterior)
        {
            for (const auto* active : scene.getActiveCells())
            {
                if (!active) continue;
                auto cell = captureCell(*active->getCell());
                if (cell.kind == CellKind::Exterior && cell.id == result.local.id && validCell(cell))
                    result.activeExteriors.push_back(std::move(cell));
            }
        }
        return result;
    }
}
