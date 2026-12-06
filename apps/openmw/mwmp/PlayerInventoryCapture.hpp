#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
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
            const auto& ref = item.getCellRef().getRefId();
            // Generated IDs have no portable meaning in another engine.
            if (!ref.getIf<ESM::StringRefId>()) return std::nullopt;
            const auto id = canonicalInventoryId(ref.toString());
            auto& total = result.items[id];
            if (static_cast<std::uint64_t>(total) + static_cast<unsigned>(count) > maxInventoryCount)
                return std::nullopt;
            total += static_cast<unsigned>(count);
            if (result.items.size() > maxInventoryEntries) return std::nullopt;
        }
        if (!validInventory(result)) return std::nullopt;
        return std::move(result.items);
    }
}
