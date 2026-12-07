#pragma once
#include "PlayerCellCapture.hpp"
#include <components/openmw-mp/ObjectSnapshot.hpp>
#include "../mwworld/refdata.hpp"
#include "../mwworld/cellref.hpp"

namespace mwmp
{
    // Read-only capture of native, content-backed interactive ESM3 objects.
    inline std::vector<ObjectState> captureObjects(MWWorld::CellStore* store, bool& complete)
    {
        complete = false;
        std::vector<ObjectState> objects;
        if (!store) return objects;
        const auto cell = captureCell(*store->getCell());
        if (!validCell(cell) || cell.kind == CellKind::Unavailable) return objects;
        bool incomplete = false;
        std::set<std::pair<std::int32_t, std::uint32_t>> ids;
        const bool visited = store->forEach([&](const MWWorld::Ptr& ptr) {
            ObjectKind kind;
            switch (ptr.getType())
            {
                case ESM::REC_DOOR: kind = ObjectKind::Door; break;
                case ESM::REC_CONT: kind = ObjectKind::Container; break;
                case ESM::REC_ACTI: kind = ObjectKind::Activator; break;
                default: return true;
            }
            const auto ref = ptr.getCellRef().getRefNum();
            if (!ref.hasContentFile()) return true;
            const auto base = ptr.getCellRef().getRefId();
            if (!base.is<ESM::StringRefId>() || !ref.mIndex
                || !ids.emplace(ref.mContentFile, ref.mIndex).second)
            { incomplete = true; return true; }
            const auto& pos = ptr.getRefData().getPosition();
            const auto count = ptr.getCellRef().getCount();
            ObjectState value{ref.mContentFile, ref.mIndex, std::string(base.getRefIdString()), kind,
                ptr.getRefData().isEnabled(), static_cast<std::uint32_t>(std::max(0, count)),
                {pos.pos[0], pos.pos[1], pos.pos[2]}, {pos.rot[0], pos.rot[1], pos.rot[2]}, ptr.getCellRef().getScale()};
            if (!validObjectState(cell, value) || objects.size() >= maxObjectStates)
            { incomplete = true; return true; }
            objects.push_back(std::move(value));
            return true;
        }, true);
        std::sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) {
            return std::tie(a.contentFile, a.reference) < std::tie(b.contentFile, b.reference);
        });
        complete = visited && !incomplete;
        return objects;
    }
}
