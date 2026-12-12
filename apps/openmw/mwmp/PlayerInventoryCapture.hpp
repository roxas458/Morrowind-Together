#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
#include "NativeContainerState.hpp"
#include <components/esm/refid.hpp>
#include "../mwworld/class.hpp"
#include "../mwworld/inventorystore.hpp"
#include <optional>

namespace mwmp
{
    inline std::optional<InventoryItems> captureInventory(const MWWorld::Ptr& player)
    {
        if (player.isEmpty()) return std::nullopt;
        const auto& inv = player.getClass().getInventoryStore(player);
        PlayerInventory result{1, {}};
        for (const auto& item : inv)
        {
            const auto count = item.getCellRef().getCount();
            if (count <= 0) continue;
            // This ledger is only for transferable stacks. Never advertise
            // unsupported state as an equivalent default-condition item.
            const auto key = nativeStackKey(item);
            if (!key) continue;
            auto& total = result.items[*key];
            if (static_cast<std::uint64_t>(total) + static_cast<unsigned>(count) > maxInventoryCount)
                return std::nullopt;
            total += static_cast<unsigned>(count);
            if (result.items.size() > maxInventoryEntries) return std::nullopt;
        }
        if (!validInventory(result)) return std::nullopt;
        return std::move(result.items);
    }
}
