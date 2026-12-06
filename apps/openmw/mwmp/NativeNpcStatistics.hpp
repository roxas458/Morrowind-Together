#pragma once
#include <components/openmw-mp/NpcStatistics.hpp>
#include <components/esm/attr.hpp>
#include <components/esm3/statstate.hpp>
#include "../mwmechanics/creaturestats.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/ptr.hpp"

namespace mwmp
{
    inline NpcStatistics captureNpcStatistics(const MWWorld::Ptr& ptr)
    {
        if (ptr.isEmpty() || !ptr.getClass().isActor()) return {};
        const auto& stats = ptr.getClass().getCreatureStats(ptr);
        NpcStatistics result;
        const auto level = stats.getLevel();
        if (level < 1) return {};
        result.present = true;
        result.level = static_cast<std::uint32_t>(level);
        result.dead = stats.isDead();
        for (int i = 0; i < 3; ++i)
        {
            const auto& value = stats.getDynamic(i);
            result.dynamics[i] = {value.getBase(), value.getModifier(), value.getCurrent()};
        }
        if (result.dead) result.dynamics[0].current = 0.f;
        const auto& attrs = stats.getAttributes();
        static_assert(ESM::Attribute::Length == 8);
        for (int i = 0; i < ESM::Attribute::Length; ++i)
        {
            const auto it = attrs.find(ESM::Attribute::indexToRefId(i));
            if (it == attrs.end()) continue;
            const auto& attr = it->second;
            result.attributes[i] = {true, attr.getBase(), attr.getModifier(), attr.getDamage(), 0.f};
        }
        return validNpcStatistics(result) ? result : NpcStatistics{};
    }

    inline bool applyNpcStatistics(MWBase::MechanicsManager& mechanics, const MWWorld::Ptr& ptr,
        const NpcStatistics& value)
    {
        if (!value.present || !validNpcStatistics(value) || ptr.isEmpty()
            || !ptr.isInCell() || !ptr.getClass().isActor()) return false;
        auto& stats = ptr.getClass().getCreatureStats(ptr);
        if (!value.dead && stats.isDead()) mechanics.resurrect(ptr);
        if (stats.getLevel() != static_cast<int>(value.level)) stats.setLevel(static_cast<int>(value.level));
        // Attribute updates can recalculate magicka/fatigue; apply dynamics afterwards.
        for (int i = 0; i < ESM::Attribute::Length; ++i)
        {
            const auto& remote = value.attributes[i];
            const auto id = ESM::Attribute::indexToRefId(i);
            if (!remote.present || !stats.getAttributes().contains(id)) continue;
            auto next = stats.getAttribute(id);
            ESM::StatState<float> state;
            state.mBase = remote.base; state.mMod = remote.modifier; state.mDamage = remote.damage;
            next.readState(state);
            if (next != stats.getAttribute(id)) stats.setAttribute(id, next);
        }
        // Health last, through the engine's normal state transition.
        for (const int i : {1, 2, 0})
        {
            const auto& remote = value.dynamics[i];
            const MWMechanics::DynamicStat<float> next(remote.base, remote.modifier, remote.current);
            if (next != stats.getDynamic(i)) stats.setDynamic(i, next);
        }
        return true;
    }
}
