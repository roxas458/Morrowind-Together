#pragma once
#include <cmath>
#include <cstdint>
#include <optional>
#include <algorithm>

namespace mwmp
{
    enum class DoorMotion : std::uint8_t { Idle, Opening, Closing };
    inline constexpr float doorMaxAngle = 1.57079632679f;
    struct DoorSnapshot
    {
        bool present = false, teleport = false, locked = false;
        std::int32_t lockLevel = 0;
        DoorMotion motion = DoorMotion::Idle;
        float angle = 0.f;
        // Optional trap observation. Unknown is retained for legacy archives.
        bool trapKnown = false, trapArmed = false;
        bool operator==(const DoorSnapshot&) const = default;
    };
    inline bool validDoorSnapshot(const DoorSnapshot& value)
    {
        if (!value.present) return value == DoorSnapshot{};
        if (value.trapArmed && !value.trapKnown) return false;
        if (value.lockLevel < -1000000 || value.lockLevel > 1000000
            || static_cast<unsigned>(value.motion) > static_cast<unsigned>(DoorMotion::Closing)
            || !std::isfinite(value.angle) || value.angle < 0.f || value.angle > doorMaxAngle) return false;
        return !value.teleport || (value.angle == 0.f && value.motion == DoorMotion::Idle);
    }
    // Native door activation reverses an opening door, opens a closing door,
    // and closes a stationary partially/open door.
    inline DoorMotion nextDoorMotion(const DoorSnapshot& state)
    {
        if (state.motion == DoorMotion::Opening
            || (state.motion == DoorMotion::Idle && state.angle > 0.001f))
            return DoorMotion::Closing;
        return DoorMotion::Opening;
    }
    inline std::optional<float> doorStep(float current, float target, float elapsed)
    {
        if (!std::isfinite(current) || !std::isfinite(target) || !std::isfinite(elapsed)
            || current < -0.005f || current > doorMaxAngle + 0.005f
            || target < 0.f || target > doorMaxAngle || elapsed <= 0.f) return std::nullopt;
        const float delta = target - current;
        const float limit = doorMaxAngle * std::min(elapsed, 0.25f);
        return std::abs(delta) <= 0.001f ? 0.f : std::clamp(delta, -limit, limit);
    }
}
