#pragma once
#include <components/openmw-mp/WorldSync.hpp>
#include <algorithm>

namespace mwmp
{
    enum class WorldTimeMode { Local, Follow, CatchUp, Hold, Incompatible };
    struct WorldTimePlan
    {
        double advanceHours = 0.0;
        WorldTimeMode mode = WorldTimeMode::Local;
    };
    inline constexpr double maxWorldClockGap = 48.0; // hours; require compatible saves beyond this
    inline constexpr double worldClockTolerance = 1.0 / 60.0; // one game minute
    inline constexpr double worldCatchupRate = 0.25; // additional game hours per real second

    // No prediction past a server-confirmed clock and no backwards native calendar writes.
    // The local owner's native time remains the source unless it must catch up to a checkpoint.
    inline WorldTimePlan planWorldTime(double localHours, float nativeScale, const SharedWorld& shared,
        bool localOwner, double dt)
    {
        if (!std::isfinite(localHours) || localHours < 0 || !std::isfinite(nativeScale) || nativeScale < 0
            || !std::isfinite(dt) || dt <= 0) return {};
        const double seconds = std::min(dt, 0.2);
        const double localAdvance = seconds * static_cast<double>(nativeScale) / 3600.0;
        if (!validSharedWorld(shared)) return {localAdvance, WorldTimeMode::Local};
        const double gap = worldHours(shared.values) - localHours;
        const bool follower = shared.owner && !localOwner;
        if (!follower && gap <= 0) return {localAdvance, WorldTimeMode::Local};
        if (follower && gap <= 0) return {0.0, WorldTimeMode::Hold};
        if (gap > maxWorldClockGap) return {localAdvance, WorldTimeMode::Incompatible};

        const double base = follower ? seconds * static_cast<double>(shared.values.timeScale) / 3600.0 : localAdvance;
        const double correction = gap > worldClockTolerance ? seconds * worldCatchupRate : 0.0;
        // An owner or a candidate may progress normally beyond a frozen checkpoint.
        if (!follower) return {std::max(localAdvance, std::min(gap, base + correction)),
            gap > worldClockTolerance ? WorldTimeMode::CatchUp : WorldTimeMode::Local};
        return {std::min(gap, base + correction),
            gap > worldClockTolerance ? WorldTimeMode::CatchUp : WorldTimeMode::Follow};
    }
}
