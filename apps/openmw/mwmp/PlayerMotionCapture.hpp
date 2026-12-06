#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include "../mwrender/animation.hpp"
#include <algorithm>
#include <cmath>

namespace mwmp
{
    inline PlayerMotion captureMotion(const MWRender::Animation* animation)
    {
        PlayerMotion result;
        if (!animation) return result;
        const auto active = animation->getActiveGroup(MWRender::BoneGroup_LowerBody);
        std::size_t longest = 0;
        // Strip weapon-specific suffixes by matching the longest known movement prefix.
        // Never send arbitrary scripted animation names.
        for (unsigned i = 0; i < motionNames.size(); ++i)
        {
            const auto group = motionNames[i];
            if (group.size() > longest && active.starts_with(group))
            {
                result.group = static_cast<MotionGroup>(i);
                longest = group.size();
            }
        }
        float speed = 1.f;
        if (longest && animation->getInfo(active, nullptr, &speed) && std::isfinite(speed))
            result.speed = std::clamp(speed, 0.1f, 4.f);
        const auto angle = [](float a) { return std::isfinite(a) ? std::clamp(a, -3.14159f, 3.14159f) : 0.f; };
        result.headYaw = angle(animation->getHeadYaw());
        result.headPitch = angle(animation->getHeadPitch());
        result.upperBodyYaw = angle(animation->getUpperBodyYawRadians());
        result.legsYaw = angle(animation->getLegsYawRadians());
        result.bodyPitch = angle(animation->getBodyPitchRadians());
        return result;
    }
}
