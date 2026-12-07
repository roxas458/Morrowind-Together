#pragma once
#include "PlayerCellCapture.hpp"
#include <components/openmw-mp/ObjectSnapshot.hpp>
#include "../mwworld/refdata.hpp"
#include "../mwworld/cellref.hpp"
#include <optional>

namespace mwmp
{
    inline std::optional<ObjectKind> nativeObjectKind(const MWWorld::Ptr& ptr)
    {
        switch (ptr.getType())
        {
            case ESM::REC_DOOR: return ObjectKind::Door;
            case ESM::REC_CONT: return ObjectKind::Container;
            case ESM::REC_ACTI: return ObjectKind::Activator;
            default: return std::nullopt;
        }
    }

    inline std::optional<ObjectState> captureObjectState(const MWWorld::Ptr& ptr, const PlayerCell& cell)
    {
        if (ptr.isEmpty() || !ptr.isInCell()) return std::nullopt;
        const auto kind = nativeObjectKind(ptr);
        const auto ref = ptr.getCellRef().getRefNum();
        const auto base = ptr.getCellRef().getRefId();
        if (!kind || !ref.hasContentFile() || !base.is<ESM::StringRefId>()) return std::nullopt;
        const auto& pos = ptr.getRefData().getPosition();
        ObjectState value{ref.mContentFile, ref.mIndex, std::string(base.getRefIdString()), *kind,
            ptr.getRefData().isEnabled(), static_cast<std::uint32_t>(std::max(0, ptr.getCellRef().getCount())),
            {pos.pos[0], pos.pos[1], pos.pos[2]}, {pos.rot[0], pos.rot[1], pos.rot[2]}, ptr.getCellRef().getScale()};
        if (!validObjectState(cell, value)) return std::nullopt;
        return value;
    }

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
            if (!nativeObjectKind(ptr) || !ptr.getCellRef().hasContentFile()) return true;
            auto value = captureObjectState(ptr, cell);
            if (!value || !ids.emplace(value->contentFile, value->reference).second || objects.size() >= maxObjectStates)
            { incomplete = true; return true; }
            objects.push_back(std::move(*value));
            return true;
        }, true);
        std::sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) {
            return std::tie(a.contentFile, a.reference) < std::tie(b.contentFile, b.reference);
        });
        complete = visited && !incomplete;
        return objects;
    }
}
