#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <optional>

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
    // A compact canonical stack key retains the existing bounded string wire
    // layout. Ordinary default-state records still use their original ID.
    // The reserved namespace is never interpreted as an ESM base record.
    inline constexpr std::string_view itemVariantPrefix = "~mt1~";
    struct ItemInstance
    {
        std::string base, soul;
        int condition = -1;
        float enchantment = -1.f, remainder = 0.f;
        bool operator==(const ItemInstance&) const = default;
    };
    inline bool validItemBase(std::string_view id)
    {
        return !id.empty() && id.size() <= 128 && id.find('\0') == std::string_view::npos
            && !id.starts_with(itemVariantPrefix) && canonicalInventoryId(id) == id;
    }
    inline bool validItemInstance(const ItemInstance& v)
    {
        return validItemBase(v.base) && (v.soul.empty() || validItemBase(v.soul))
            && v.condition >= -1 && v.condition <= 10000000
            && std::isfinite(v.enchantment) && (v.enchantment == -1.f || (v.enchantment >= 0.f && v.enchantment <= 1e8f))
            && std::isfinite(v.remainder) && v.remainder > -1.f && v.remainder < 1.f
            && (v.condition != -1 || v.remainder == 0.f);
    }
    inline std::optional<std::string> encodeItemInstance(const ItemInstance& v)
    {
        if (!validItemInstance(v)) return std::nullopt;
        if (v.condition == -1 && v.enchantment == -1.f && v.remainder == 0.f && v.soul.empty()) return v.base;
        if (v.base.find('|') != std::string::npos || v.soul.find('|') != std::string::npos) return std::nullopt;
        auto hex = [](float f) {
            char buffer[8];
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer), std::bit_cast<std::uint32_t>(f == 0.f ? 0.f : f), 16);
            return std::string(buffer, result.ptr);
        };
        auto key = std::string(itemVariantPrefix) + v.base + '|' + std::to_string(v.condition)
            + '|' + hex(v.enchantment) + '|' + hex(v.remainder) + '|' + v.soul;
        if (key.size() > 128) return std::nullopt;
        return key;
    }
    inline std::optional<ItemInstance> decodeItemInstance(std::string_view key)
    {
        if (key.empty() || key.size() > 128) return std::nullopt;
        if (!key.starts_with(itemVariantPrefix))
        {
            if (!validItemBase(key)) return std::nullopt;
            return ItemInstance{std::string(key), {}};
        }
        auto rest = key.substr(itemVariantPrefix.size());
        std::array<std::string_view, 5> fields;
        for (unsigned i = 0; i < 4; ++i)
        {
            const auto sep = rest.find('|');
            if (sep == std::string_view::npos) return std::nullopt;
            fields[i] = rest.substr(0, sep); rest.remove_prefix(sep + 1);
        }
        fields[4] = rest;
        ItemInstance v{std::string(fields[0]), std::string(fields[4])};
        auto parse = [](std::string_view s, auto& value, int radix) {
            if (s.empty()) return false;
            const auto result = std::from_chars(s.data(), s.data() + s.size(), value, radix);
            return result.ec == std::errc{} && result.ptr == s.data() + s.size();
        };
        std::uint32_t charge{}, remainder{};
        if (!parse(fields[1], v.condition, 10) || !parse(fields[2], charge, 16) || !parse(fields[3], remainder, 16)) return std::nullopt;
        v.enchantment = std::bit_cast<float>(charge); v.remainder = std::bit_cast<float>(remainder);
        const auto canonical = encodeItemInstance(v);
        if (!canonical || *canonical != key) return std::nullopt;
        return v;
    }
    inline bool validInventory(const PlayerInventory& inventory)
    {
        if (!inventory.revision || inventory.items.size() > maxInventoryEntries) return false;
        std::uint64_t total = 0;
        for (const auto& [id, count] : inventory.items)
        {
            if (!decodeItemInstance(id) || !count || count > maxInventoryCount) return false;
            total += count;
            if (total > maxInventoryTotal) return false;
        }
        return true;
    }
}
