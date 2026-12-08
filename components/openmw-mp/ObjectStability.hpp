#pragma once
#include <components/openmw-mp/ObjectAuthority.hpp>
#include <components/openmw-mp/ObjectBinding.hpp>
#include <algorithm>
#include <tuple>

namespace mwmp
{
    inline constexpr auto objectHeartbeat = std::chrono::milliseconds(1200);
    inline bool objectBatchDue(const ObjectBatch& acknowledged, const ObjectBatch& candidate,
        std::chrono::steady_clock::time_point sent, std::chrono::steady_clock::time_point now)
    {
        return !objectLocalGrantFresh(sent, now) || now - sent >= objectHeartbeat
            || acknowledged.cell != candidate.cell || acknowledged.complete != candidate.complete
            || acknowledged.objects != candidate.objects;
    }
    inline auto objectCapturePriority(const ObjectState& value)
    {
        const unsigned priority = value.contentFile == -1 ? 0
            : value.kind == ObjectKind::GroundItem && value.count == 0 ? 1
            : value.kind == ObjectKind::GroundItem ? 3 : 2;
        return std::tuple{priority, value.contentFile, value.reference};
    }
    inline bool retainObjectCapture(std::vector<ObjectState>& records, ObjectState value)
    {
        const auto pos = std::lower_bound(records.begin(), records.end(), value,
            [](const auto& a, const auto& b) { return objectCapturePriority(a) < objectCapturePriority(b); });
        if (records.size() < maxObjectStates)
        {
            records.insert(pos, std::move(value));
            return true;
        }
        if (pos != records.end())
        {
            records.insert(pos, std::move(value));
            records.pop_back();
        }
        return false;
    }
}
