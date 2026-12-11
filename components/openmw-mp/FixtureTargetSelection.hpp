#pragma once
#include <array>
#include <cstdint>
#include <cmath>
#include <span>

namespace mwmp
{
    // Experimental fixture targeting only. No AI commands or damage events.
    struct FixtureTargetCandidate
    {
        std::uint64_t id = 0;
        float distanceSquared = 0.f;
        bool eligible = false;
    };

    inline constexpr std::uint64_t selectFixtureTarget(std::span<const FixtureTargetCandidate> candidates,
        std::uint64_t current)
    {
        const FixtureTargetCandidate* best = nullptr;
        const FixtureTargetCandidate* retained = nullptr;
        for (const auto& candidate : candidates)
        {
            // Bounded positive comparison also rejects NaN and infinity.
            if (!candidate.id || !candidate.eligible || !(candidate.distanceSquared >= 0.f)
                || candidate.distanceSquared > 1e12f) continue;
            if (candidate.id == current) retained = &candidate;
            if (!best || candidate.distanceSquared < best->distanceSquared
                || (candidate.distanceSquared == best->distanceSquared && candidate.id < best->id))
                best = &candidate;
        }
        // Keep the existing valid target unless the challenger is at least
        // 20 percent closer (squared-distance factor 0.64).
        if (retained && (!best || best->distanceSquared >= retained->distanceSquared * 0.64f))
            return retained->id;
        return best ? best->id : 0;
    }

    inline constexpr bool fixtureTargetSelectionSelfTest()
    {
        std::array<FixtureTargetCandidate, 4> candidates{{{5, 100.f, true}, {3, 100.f, true},
            {9, 1.f, false}, {0, 0.f, true}}};
        if (selectFixtureTarget(candidates, 0) != 3 || selectFixtureTarget(candidates, 5) != 5) return false;
        candidates[1].distanceSquared = 63.f;
        if (selectFixtureTarget(candidates, 5) != 3) return false;
        candidates[1].eligible = false;
        if (selectFixtureTarget(candidates, 3) != 5) return false;
        candidates[0].distanceSquared = -1.f;
        return selectFixtureTarget(candidates, 5) == 0;
    }
    static_assert(fixtureTargetSelectionSelfTest());
}
