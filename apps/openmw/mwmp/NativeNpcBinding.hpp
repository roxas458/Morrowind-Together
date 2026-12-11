#pragma once
#include <components/openmw-mp/RuntimeSelection.hpp>
#include "NpcCapture.hpp"
#include <components/openmw-mp/NpcBinding.hpp>

namespace mwmp
{
    // Match to loaded native ESM3 objects only; the visitor must not retain Ptrs.
    template<class Visitor>
    NpcBindingSummary bindNativeNpcs(const MWWorld::Ptr& player, MWWorld::CellStore* store, const NpcBatch& batch, Visitor&& visitor, const NpcCellClaims* claims = nullptr)
    {
        if (player.isEmpty() || !player.isInCell() || !store) return {};
        const auto cell = captureCell(*store->getCell());
        if (cell.kind == CellKind::Unavailable || cell != batch.cell) return {};
        RequestedStaticRefs requested;
        for (const auto& actor : batch.actors)
            if (!claims || !claims->ambiguous(actor)) requested.add(actor.contentFile, actor.reference);
        NpcBindingIndex<MWWorld::Ptr> index;
        if (!requested.empty()) store->forEach([&](const MWWorld::Ptr& ptr) {
            if (ptr == player || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
            const auto ref = ptr.getCellRef().getRefNum();
            if (!requested.contains(ref.mContentFile, ref.mIndex)) return true;
            const auto base = ptr.getCellRef().getRefId();
            if (ref.hasContentFile() && ref.mIndex && base.is<ESM::StringRefId>())
                index.add(ref.mContentFile, ref.mIndex, base.getRefIdString(), ptr);
            return true;
        });
        return bindNpcBatch(cell, batch, index, std::forward<Visitor>(visitor), claims);
    }
}
