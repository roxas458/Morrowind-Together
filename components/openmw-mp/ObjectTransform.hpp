#pragma once
#include <components/openmw-mp/ObjectBinding.hpp>
#include <algorithm>
#include <cmath>
#include <optional>

namespace mwmp
{
    struct ObjectTransform
    {
        std::array<float, 3> position{}, rotation{};
    };

    // Existing door-specific hinge handling remains independent.
    inline bool supportsObjectTransform(ObjectKind kind)
    {
        return kind == ObjectKind::Container || kind == ObjectKind::Activator || kind == ObjectKind::GroundItem;
    }

    inline std::optional<ObjectTransform> correctObjectTransform(const PlayerCell& cell,
        const ObjectTransform& current, const ObjectState& target, float elapsed)
    {
        if (!supportsObjectTransform(target.kind) || !target.enabled || !target.count
            || !validObjectState(cell, target) || !npcPositionInCell(cell, current.position)
            || !std::isfinite(elapsed) || elapsed <= 0.f) return std::nullopt;
        float distanceSquared = 0.f;
        for (unsigned i = 0; i < 3; ++i)
        {
            if (!std::isfinite(current.rotation[i]) || std::abs(current.rotation[i]) > 1000.f)
                return std::nullopt;
            const float delta = target.position[i] - current.position[i];
            distanceSquared += delta * delta;
        }
        const float alpha = 1.f - std::exp(-10.f * std::min(elapsed, 0.25f));
        const bool snap = distanceSquared > 512.f * 512.f;
        ObjectTransform next = current;
        for (unsigned i = 0; i < 3; ++i)
        {
            // Do not repeatedly write equivalent transforms to the native scene.
            if (distanceSquared > 0.0001f)
                next.position[i] = snap || distanceSquared <= 0.25f
                    ? target.position[i] : std::lerp(current.position[i], target.position[i], alpha);
            const float delta = npcAngleDelta(current.rotation[i], target.rotation[i]);
            if (std::abs(delta) > 0.0001f)
                next.rotation[i] = current.rotation[i] + (snap || std::abs(delta) <= 0.005f ? delta : alpha * delta);
            if (!std::isfinite(next.rotation[i]) || std::abs(next.rotation[i]) > 1000.f)
                next.rotation[i] = std::remainder(next.rotation[i], 6.28318530718f);
        }
        if (!npcPositionInCell(cell, next.position)) return std::nullopt;
        return next;
    }
}
