#pragma once
#include <components/misc/constants.hpp>
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include "../mwbase/world.hpp"
#include "../mwphysics/constants.hpp"
#include "../mwphysics/raycasting.hpp"
#include <osg/Math>

namespace mwmp
{
    // Linear interpolation can cut through a step between two valid foot positions.
    // Probe only the missing vertical interval. Never move a stationary actor, pull
    // an airborne actor down, or allow a higher floor to override either endpoint.
    inline void supportBufferedPose(const MWBase::World& world, NetworkPose& pose,
        const std::array<float, 3>& target, float previousZ)
    {
        if (!pose.grounded || pose.position == target) return;
        const auto& p = pose.position;
        const float high = std::min(p[2] + Constants::sStepSizeUp, std::max(previousZ, target[2]));
        if (high <= p[2] || (p[0] == target[0] && p[1] == target[1])) return;
        const auto* rays = world.getRayCasting();
        if (!rays) return;
        const auto hit = rays->castRay({p[0], p[1], high}, {p[0], p[1], p[2] - MWPhysics::sGroundOffset},
            MWPhysics::CollisionType_World | MWPhysics::CollisionType_HeightMap);
        static const float walkable = std::cos(osg::DegreesToRadians(Constants::sMaxSlope));
        if (hit.mHit && hit.mHitNormal.z() > walkable && std::isfinite(hit.mHitPos.z()))
            pose.position[2] = std::clamp(hit.mHitPos.z() + MWPhysics::sGroundOffset, p[2], high);
    }
}
