#pragma once
#include "NativeNpcBinding.hpp"
#include <components/openmw-mp/NpcTransform.hpp>

namespace mwmp
{
    // Use World APIs to keep the native rendering and physics state in sync.
    // Called only for a remote authority, after identity and cell checks.
    inline bool applyNativeNpcTransform(MWBase::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const NpcState& target, float elapsed)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || captureCell(*ptr.getCell()->getCell()) != cell
            || !ptr.getRefData().isEnabled() || !ptr.getRefData().getBaseNode()) return false;
        const auto& pos = ptr.getRefData().getPosition();
        const NpcTransform current{{pos.pos[0], pos.pos[1], pos.pos[2]},
            {pos.rot[0], pos.rot[1], pos.rot[2]}};
        const auto corrected = correctNpcTransform(cell, current, target, elapsed);
        if (!corrected) return false;
        auto moved = ptr;
        if (corrected->position != current.position)
            moved = world.moveObject(ptr, ptr.getCell(),
                osg::Vec3f(corrected->position[0], corrected->position[1], corrected->position[2]), true);
        if (!moved.isEmpty() && corrected->rotation != current.rotation)
            world.rotateObject(moved, osg::Vec3f(corrected->rotation[0], corrected->rotation[1], corrected->rotation[2]));
        return !moved.isEmpty();
    }
}
