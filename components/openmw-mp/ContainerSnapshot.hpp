#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
#include <optional>
#include <vector>
#include <utility>

namespace mwmp
{
    constexpr unsigned maxContainerEntries = 32;
    constexpr unsigned maxContainerBatchBytes = 16384;
    constexpr std::uint32_t maxContainerItemCount = 100000;
    struct ContainerSnapshot
    {
        bool present = false; // absent is unsupported/unresolved, never an empty inventory
        InventoryItems items;
        bool operator==(const ContainerSnapshot&) const = default;
    };
    inline bool validContainerSnapshot(const ContainerSnapshot& value)
    {
        if (!value.present) return value.items.empty();
        if (value.items.size() > maxContainerEntries || !validInventory({1, value.items})) return false;
        for (const auto& [id, count] : value.items)
            if (count > maxContainerItemCount) return false;
        return true;
    }
    inline unsigned containerPayloadBytes(const ContainerSnapshot& value)
    {
        if (!value.present) return 0;
        unsigned size = 1;
        for (const auto& [id, count] : value.items) size += 6 + static_cast<unsigned>(id.size());
        return size;
    }
    using ContainerDelta = std::vector<std::pair<std::string, int>>;
    inline std::optional<ContainerDelta> planContainerDelta(const ContainerSnapshot& local,
        const ContainerSnapshot& target)
    {
        if (!local.present || !target.present || !validContainerSnapshot(local) || !validContainerSnapshot(target))
            return std::nullopt;
        ContainerDelta result;
        for (const auto& [id, count] : local.items)
        {
            const auto next = target.items.find(id);
            const int desired = next == target.items.end() ? 0 : static_cast<int>(next->second);
            if (desired < static_cast<int>(count)) result.emplace_back(id, desired - static_cast<int>(count));
        }
        for (const auto& [id, count] : target.items)
        {
            const auto old = local.items.find(id);
            const int previous = old == local.items.end() ? 0 : static_cast<int>(old->second);
            if (static_cast<int>(count) > previous) result.emplace_back(id, static_cast<int>(count) - previous);
        }
        return result;
    }
}
