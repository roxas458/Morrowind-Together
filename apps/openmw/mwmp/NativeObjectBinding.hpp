#pragma once
#include "ObjectCapture.hpp"
#include <components/openmw-mp/ObjectBinding.hpp>

namespace mwmp
{
    template<class Visitor>
    ObjectBindingSummary bindNativeObjects(MWWorld::CellStore* store, const ObjectBatch& batch,
        const ObjectCellClaims& claims, Visitor&& visitor)
    {
        if (!store) return {};
        const auto cell = captureCell(*store->getCell());
        if (cell != batch.cell || cell.kind == CellKind::Unavailable) return {};
        ObjectBindingIndex<MWWorld::Ptr> index;
        store->forEach([&](const MWWorld::Ptr& ptr) {
            const auto kind = nativeObjectKind(ptr);
            if (!kind) return true;
            const auto ref = ptr.getCellRef().getRefNum();
            const auto base = ptr.getCellRef().getRefId();
            if (ref.hasContentFile() && ref.mIndex && base.is<ESM::StringRefId>())
                index.add(ref.mContentFile, ref.mIndex, base.getRefIdString(), *kind, ptr);
            return true;
        }, true);
        return bindObjectBatch(cell, batch, index, claims, std::forward<Visitor>(visitor));
    }
}
