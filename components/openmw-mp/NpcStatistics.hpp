#pragma once
#include <components/openmw-mp/PlayerStatistics.hpp>
namespace mwmp
{
    struct NpcStatistics
    {
        bool present = false;
        std::uint32_t level = 1;
        bool dead = false;
        std::array<DynamicValue, 3> dynamics{};
        std::array<StatisticValue, 8> attributes{};
        bool operator==(const NpcStatistics&) const = default;
    };
    inline bool validNpcStatistics(const NpcStatistics& value)
    {
        if (!value.present) return value == NpcStatistics{};
        if (!value.level || value.level > 1000000) return false;
        for (const auto& stat : value.dynamics)
            if (!validStatisticNumber(stat.base) || !validStatisticNumber(stat.modifier)
                || !validStatisticNumber(stat.current) || stat.base < 0.f) return false;
        if (value.dynamics[0].current < 0.f || value.dynamics[1].current < 0.f
            || (value.dead ? value.dynamics[0].current != 0.f : value.dynamics[0].current < 1.f)) return false;
        for (const auto& attr : value.attributes)
            if (!validStatisticValue(attr, false)) return false;
        return true;
    }
}
