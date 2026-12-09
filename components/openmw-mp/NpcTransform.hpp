#pragma once
#include <components/openmw-mp/NpcSnapshot.hpp>
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include <algorithm>
#include <cmath>
#include <optional>

namespace mwmp
{
    struct NpcTransform
    {
        std::array<float, 3> position{}, rotation{};
    };

    // ESM3 exterior grid cells have size 8192 world units, including negative coordinates.
    inline bool npcPositionInCell(const PlayerCell& cell, const std::array<float, 3>& position)
    {
        for (float v : position)
            if (!std::isfinite(v) || std::abs(v) > 1e8f) return false;
        if (!validCell(cell) || cell.kind == CellKind::Unavailable) return false;
        if (cell.kind == CellKind::Interior) return true;
        return std::floor(static_cast<double>(position[0]) / 8192.0) == cell.x
            && std::floor(static_cast<double>(position[1]) / 8192.0) == cell.y;
    }

    inline float npcAngleDelta(float from, float to)
    {
        return shortestRotationDelta(from, to);
    }

    // Exponential convergence with bounded dt; large discrepancies snap to the authoritative
    // transform only within the same cell. No cross-cell movement or extrapolation.
    inline std::optional<NpcTransform> correctNpcTransform(const PlayerCell& cell,
        const NpcTransform& current, const NpcState& target, float elapsed)
    {
        if (!npcPositionInCell(cell, current.position) || !npcPositionInCell(cell, target.position)
            || !std::isfinite(elapsed) || elapsed <= 0.f) return std::nullopt;
        float distanceSquared = 0.f;
        for (unsigned i = 0; i < 3; ++i)
        {
            if (!std::isfinite(current.rotation[i]) || !std::isfinite(target.rotation[i])
                || std::abs(current.rotation[i]) > 1000.f || std::abs(target.rotation[i]) > 1000.f)
                return std::nullopt;
            const float delta = target.position[i] - current.position[i];
            distanceSquared += delta * delta;
        }
        const float alpha = 1.f - std::exp(-8.f * interpolationFrameTime(elapsed));
        const bool snap = distanceSquared > interpolationTeleportDistance * interpolationTeleportDistance;
        NpcTransform result = current;
        for (unsigned i = 0; i < 3; ++i)
        {
            result.position[i] = snap || distanceSquared < 0.25f
                ? target.position[i] : std::lerp(current.position[i], target.position[i], alpha);
            const float delta = npcAngleDelta(current.rotation[i], target.rotation[i]);
            result.rotation[i] = std::remainder(current.rotation[i]
                + (snap || std::abs(delta) < 0.005f ? delta : alpha * delta), 6.28318530718f);
        }
        if (!npcPositionInCell(cell, result.position)) return std::nullopt;
        return result;
    }
}
