#pragma once
#include "NpcCapture.hpp"
#include <components/openmw-mp/NpcBinding.hpp>

namespace mwmp
{
    // Match to loaded native ESM3 objects only; the visitor must not retain Ptrs.
    template<class Visitor>
    NpcBindingSummary bindNativeNpcs(const MWWorld::Ptr& player, const NpcBatch& batch, Visitor&& visitor)
    {
        if (player.isEmpty() || !player.isInCell()) return {};
        auto* store = player.getCell();
        const auto cell = captureCell(*store->getCell());
        if (cell.kind == CellKind::Unavailable || cell != batch.cell) return {};
        NpcBindingIndex<MWWorld::Ptr> index;
        store->forEach([&](const MWWorld::Ptr& ptr) {
            if (ptr == player || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
            const auto ref = ptr.getCellRef().getRefNum();
            const auto base = ptr.getCellRef().getRefId();
            if (ref.hasContentFile() && ref.mIndex && base.is<ESM::StringRefId>())
                index.add(ref.mContentFile, ref.mIndex, base.getRefIdString(), ptr);
            return true;
        });
        return bindNpcBatch(cell, batch, index, std::forward<Visitor>(visitor));
    }
}
