#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace mwmp
{
    // Vanilla ESM index order, not compiler-dependent engine object layout.
    struct DynamicValue
    {
        float base = 0.f, modifier = 0.f, current = 0.f;
        bool operator==(const DynamicValue&) const = default;
    };
    struct StatisticValue
    {
        bool present = false;
        float base = 0.f, modifier = 0.f, damage = 0.f, progress = 0.f;
        bool operator==(const StatisticValue&) const = default;
    };
    struct StatisticsValues
    {
        std::uint32_t level = 1, levelProgress = 0;
        bool dead = false;
        std::array<DynamicValue, 3> dynamics{};
        std::array<StatisticValue, 8> attributes{};
        std::array<StatisticValue, 27> skills{};
        bool operator==(const StatisticsValues&) const = default;
    };
    struct PlayerStatistics
    {
        std::uint32_t revision = 0;
        StatisticsValues values;
    };

    inline bool validStatisticNumber(float value)
    {
        return std::isfinite(value) && std::abs(value) <= 10000000.f;
    }
    inline bool validStatisticValue(const StatisticValue& value, bool skill)
    {
        if (!value.present) return value == StatisticValue{};
        return validStatisticNumber(value.base) && validStatisticNumber(value.modifier)
            && validStatisticNumber(value.damage) && validStatisticNumber(value.progress)
            && (skill || value.progress == 0.f);
    }
    inline bool validStatistics(const PlayerStatistics& state)
    {
        const auto& v = state.values;
        if (!state.revision || !v.level || v.level > 1000000 || v.levelProgress > 1000000) return false;
        // Fatigue may be negative; temporary modifiers and over-cap current values are legal.
        for (const auto& stat : v.dynamics)
            if (!validStatisticNumber(stat.base) || !validStatisticNumber(stat.modifier)
                || !validStatisticNumber(stat.current)) return false;
        for (const auto& stat : v.attributes) if (!validStatisticValue(stat, false)) return false;
        for (const auto& stat : v.skills) if (!validStatisticValue(stat, true)) return false;
        return true;
    }
}
