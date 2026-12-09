#pragma once
#include <components/openmw-mp/RuntimeSelection.hpp>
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
        const RequestedStaticRefs requested(batch.objects);
        ObjectBindingIndex<MWWorld::Ptr> index;
        if (!requested.empty()) store->forEach([&](const MWWorld::Ptr& ptr) {
            const auto ref = ptr.getCellRef().getRefNum();
            if (!requested.contains(ref.mContentFile, ref.mIndex)) return true;
            const auto kind = nativeObjectKind(ptr);
            if (!kind) return true;
            const auto base = ptr.getCellRef().getRefId();
            if (ref.hasContentFile() && ref.mIndex && base.is<ESM::StringRefId>())
                index.add(ref.mContentFile, ref.mIndex, base.getRefIdString(), *kind, ptr);
            return true;
        }, true);
        return bindObjectBatch(cell, batch, index, claims, std::forward<Visitor>(visitor));
    }
}
