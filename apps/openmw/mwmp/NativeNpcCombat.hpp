#pragma once
#include <components/openmw-mp/NpcCombat.hpp>
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/aisequence.hpp"
#include "../mwworld/class.hpp"
#include "../mwrender/animation.hpp"

namespace mwmp
{
    inline NpcCombat captureNpcCombat(const MWWorld::Ptr& ptr, const MWRender::Animation* animation)
    {
        NpcCombat result;
        if (ptr.isEmpty() || !ptr.getClass().isActor()) return result;
        const auto& stats = ptr.getClass().getCreatureStats(ptr);
        if (stats.isDead()) return result;
        result.engaged = stats.getAiSequence().isInCombat();
        if (!animation) return result;
        for (const auto bone : {MWRender::BoneGroup_Torso, MWRender::BoneGroup_RightArm, MWRender::BoneGroup_LowerBody})
        {
            const auto group = animation->getActiveGroup(bone);
            if (!validCombatGroup(group)) continue;
            NpcCombat state;
            state.engaged = result.engaged;
            state.group = group;
            if (animation->getMtVisualSegment(group, state.start, state.stop, state.phase, state.speed)
                && validNpcCombat(state)) return state;
        }
        return result;
    }
}
