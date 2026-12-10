#pragma once
#include <array>
#include <cmath>
#include <map>
#include <string>

namespace mwmp
{
    // A single native game hit retained locally until its matching NPC
    // authority grant. No damage values are accepted from a network packet.
    enum class DeferredHitKind { None, Melee, Ranged };
    struct DeferredNpcHit
    {
        DeferredHitKind kind = DeferredHitKind::None;
        bool successful = false;
        std::array<float, 3> values{};
        bool operator==(const DeferredNpcHit&) const = default;
    };
    inline bool validDeferredNpcHit(const DeferredNpcHit& hit)
    {
        if (hit.kind == DeferredHitKind::None) return hit == DeferredNpcHit{};
        if (hit.kind != DeferredHitKind::Melee && hit.kind != DeferredHitKind::Ranged) return false;
        for (float value : hit.values)
            if (!std::isfinite(value) || value < 0.f || value > 10000000.f
                || (!hit.successful && value != 0.f)) return false;
        return true;
    }
    inline DeferredNpcHit captureDeferredNpcHit(const std::map<std::string, float>& damages,
        bool successful, DeferredHitKind kind)
    {
        DeferredNpcHit hit{kind, successful, {}};
        if (successful)
        {
            unsigned i = 0;
            for (const char* key : {"health", "magicka", "fatigue"})
            {
                const auto found = damages.find(key);
                if (found != damages.end()) hit.values[i] = found->second;
                ++i;
            }
        }
        return validDeferredNpcHit(hit) ? hit : DeferredNpcHit{};
    }
    inline std::map<std::string, float> deferredNpcDamage(const DeferredNpcHit& hit)
    {
        if (!validDeferredNpcHit(hit) || !hit.successful) return {};
        return {{"health", hit.values[0]}, {"magicka", hit.values[1]}, {"fatigue", hit.values[2]}};
    }
    inline bool deferredNpcHitSelfTest()
    {
        const auto hit = captureDeferredNpcHit({{"health", 12.f}, {"fatigue", 5.f}, {"unused", 99.f}},
            true, DeferredHitKind::Melee);
        const auto damage = deferredNpcDamage(hit);
        if (!validDeferredNpcHit(hit) || damage.size() != 3 || damage.at("health") != 12.f
            || damage.at("fatigue") != 5.f || damage.at("magicka") != 0.f) return false;
        const auto miss = captureDeferredNpcHit({{"health", 12.f}}, false, DeferredHitKind::Ranged);
        if (!validDeferredNpcHit(miss) || !deferredNpcDamage(miss).empty()) return false;
        auto bad = hit; bad.values[0] = -1.f;
        if (validDeferredNpcHit(bad) || !deferredNpcDamage(bad).empty()) return false;
        bad = miss; bad.values[0] = 1.f;
        return !validDeferredNpcHit(bad)
            && captureDeferredNpcHit({{"health", -1.f}}, true, DeferredHitKind::Melee) == DeferredNpcHit{};
    }
}
