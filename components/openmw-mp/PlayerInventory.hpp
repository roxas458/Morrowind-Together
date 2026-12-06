#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace mwmp
{
    // A session-local aggregate of static record IDs, not ownership or individual item instances.
    using InventoryItems = std::map<std::string, std::uint32_t>;
    struct PlayerInventory
    {
        std::uint32_t revision = 0;
        InventoryItems items;
    };
    inline constexpr std::size_t maxInventoryEntries = 128;
    inline constexpr std::uint32_t maxInventoryCount = 1000000;
    inline constexpr std::uint64_t maxInventoryTotal = 10000000;
    inline std::string canonicalInventoryId(std::string_view value)
    {
        std::string result(value);
        for (auto& ch : result)
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        return result;
    }
    inline bool validInventory(const PlayerInventory& inventory)
    {
        if (!inventory.revision || inventory.items.size() > maxInventoryEntries) return false;
        std::uint64_t total = 0;
        for (const auto& [id, count] : inventory.items)
        {
            if (id.empty() || id.size() > 128 || id.find('\0') != std::string::npos
                || id != canonicalInventoryId(id) || !count || count > maxInventoryCount) return false;
            total += count;
            if (total > maxInventoryTotal) return false;
        }
        return true;
    }
}
