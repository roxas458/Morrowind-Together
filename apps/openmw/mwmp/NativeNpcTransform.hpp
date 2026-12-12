#pragma once
#include "NativeNpcBinding.hpp"
#include "NativeGroundPose.hpp"
#include <components/openmw-mp/NpcTransform.hpp>
#include <components/openmw-mp/NpcPoseTimeline.hpp>

namespace mwmp
{
    // Keep rendering, physics and native cell membership in sync. Apply the
    // buffered pose directly (a second exponential filter would add more lag).
    inline bool applyBufferedNativeNpcTransform(MWBase::World& world, const MWWorld::Ptr& ptr,
        NpcPoseTracks& tracks, RemotePlayerId owner, const NpcBatch& batch, const NpcState& target, float elapsed, NpcVisualMotion* visual = nullptr)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || captureCell(*ptr.getCell()->getCell()) != batch.cell
            || !ptr.getRefData().isEnabled() || !ptr.getRefData().getBaseNode()) return false;
        const auto& pos = ptr.getRefData().getPosition();
        const NetworkPose current{{pos.pos[0], pos.pos[1], pos.pos[2]},
            {pos.rot[0], pos.rot[1], pos.rot[2]}};
        if (!npcPositionInCell(batch.cell, current.position) || !npcPositionInCell(batch.cell, target.position)
            || !validNpcState(target)) return false;
        for (float angle : current.rotation)
            if (!std::isfinite(angle) || std::abs(angle) > 1000.f) return false;
        auto pose = tracks.sample(owner, batch, target, current, elapsed, visual);
        if (target.grounded && !target.statistics.dead)
            supportBufferedPose(world, pose, target.position, current.position[2]);
        if (!npcPositionInCell(batch.cell, pose.position)) return false;
        auto moved = ptr;
        // Ignore negligible physics/float noise rather than dirtying the scene
        // and collision representation of every idle actor on every pass.
        if (poseDistanceSquared(current, pose) > 0.01f)
            moved = world.moveObject(ptr, ptr.getCell(),
                osg::Vec3f(pose.position[0], pose.position[1], pose.position[2]), true);
        if (moved.isEmpty() || !moved.isInCell()
            || captureCell(*moved.getCell()->getCell()) != batch.cell) return false;
        bool rotate = false;
        for (unsigned i = 0; i < 3; ++i)
            rotate = rotate || std::abs(npcAngleDelta(current.rotation[i], pose.rotation[i])) > 0.001f;
        if (rotate)
            world.rotateObject(moved, osg::Vec3f(pose.rotation[0], pose.rotation[1], pose.rotation[2]));
        return true;
    }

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
