#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <cstdint>

namespace mwmp
{
    // Visual state only; no damage, targeting commands or gameplay event execution.
    struct NpcCombat
    {
        bool engaged = false;
        std::string group, start, stop;
        float phase = 0.f, speed = 1.f;
        bool operator==(const NpcCombat&) const = default;
    };
    inline bool validCombatGroup(std::string_view group)
    {
        constexpr std::string_view groups[] = {"handtohand", "weapononehand", "shortbladeonehand",
            "bluntonehand", "weapontwohand", "blunttwohand", "weapontwowide", "bowandarrow",
            "crossbow", "throwweapon", "spellcast", "shield", "attack1", "attack2", "attack3",
            "swimattack1", "swimattack2", "swimattack3"};
        return std::find(std::begin(groups), std::end(groups), group) != std::end(groups);
    }
    inline bool validCombatKey(std::string_view key)
    {
        if (key == "start" || key == "stop" || key == "loop start" || key == "loop stop") return true;
        constexpr std::string_view prefixes[] = {"chop", "slash", "thrust", "shoot", "self", "touch",
            "target", "block", "equip", "unequip"};
        constexpr std::string_view suffixes[] = {" start", " stop", " min attack", " max attack",
            " min hit", " hit", " release", " small follow start", " small follow stop",
            " medium follow start", " medium follow stop", " large follow start", " large follow stop",
            " follow start", " follow stop"};
        for (auto prefix : prefixes)
            if (key.starts_with(prefix))
                for (auto suffix : suffixes)
                    if (key.substr(prefix.size()) == suffix) return true;
        return false;
    }
    inline bool validNpcCombat(const NpcCombat& state)
    {
        if (state.group.empty())
            return state.start.empty() && state.stop.empty() && state.phase == 0.f && state.speed == 1.f;
        return validCombatGroup(state.group) && validCombatKey(state.start) && validCombatKey(state.stop)
            && std::isfinite(state.phase) && state.phase >= 0.f && state.phase <= 1.f
            && std::isfinite(state.speed) && state.speed >= 0.1f && state.speed <= 4.f;
    }
    inline bool newCombatSegment(const NpcCombat& previous, const NpcCombat& next)
    {
        return previous.group != next.group || previous.start != next.start || previous.stop != next.stop
            || next.phase + 0.2f < previous.phase;
    }
}
