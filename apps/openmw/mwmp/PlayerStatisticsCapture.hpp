#pragma once
#include <components/openmw-mp/PlayerStatistics.hpp>
#include <components/esm/attr.hpp>
#include <components/esm3/loadskil.hpp>
#include "../mwmechanics/npcstats.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/ptr.hpp"
#include <optional>

namespace mwmp
{
    inline std::optional<StatisticsValues> captureStatistics(const MWWorld::Ptr& player)
    {
        if (player.isEmpty()) return std::nullopt;
        static_assert(ESM::Attribute::Length == 8 && ESM::Skill::Length == 27);
        const auto& stats = player.getClass().getNpcStats(player);
        StatisticsValues result;
        const int level = stats.getLevel(), progress = stats.getLevelProgress();
        if (level < 1 || progress < 0) return std::nullopt;
        result.level = static_cast<std::uint32_t>(level);
        result.levelProgress = static_cast<std::uint32_t>(progress);
        result.dead = stats.isDead();
        for (int i = 0; i < 3; ++i)
        {
            const auto& value = stats.getDynamic(i);
            result.dynamics[i] = {value.getBase(), value.getModifier(), value.getCurrent()};
        }
        const auto& attrs = stats.getAttributes();
        for (int i = 0; i < ESM::Attribute::Length; ++i)
        {
            const auto it = attrs.find(ESM::Attribute::indexToRefId(i));
            if (it == attrs.end()) continue;
            const auto& value = it->second;
            result.attributes[i] = {true, value.getBase(), value.getModifier(), value.getDamage(), 0.f};
        }
        const auto& skills = stats.getSkills();
        for (int i = 0; i < ESM::Skill::Length; ++i)
        {
            const auto it = skills.find(ESM::Skill::indexToRefId(i));
            if (it == skills.end()) continue;
            const auto& value = it->second;
            result.skills[i] = {true, value.getBase(), value.getModifier(), value.getDamage(), value.getProgress()};
        }
        if (!validStatistics({1, result})) return std::nullopt;
        return result;
    }
}
