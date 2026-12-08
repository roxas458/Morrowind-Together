#pragma once
#include "NativeObjectBinding.hpp"
#include <components/openmw-mp/ObjectTransform.hpp>
#include "../mwbase/world.hpp"

namespace mwmp
{
    // Generated objects are accepted only from the caller's verified owner-scoped replica resolver.
    inline bool applyNativeObjectTransform(MWBase::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const ObjectState& target, float elapsed, bool verifiedReplica = false)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || !supportsObjectTransform(target.kind)
            || !target.enabled || !target.count || !validObjectState(cell, target)
            || !ptr.getRefData().isEnabled() || !ptr.getRefData().getBaseNode()
            || ptr.getCellRef().getCount() <= 0 || ptr.getRefData().isDeletedByContentFile()
            || !ptr.getClass().getScript(ptr).empty() || ptr.getRefData().getLuaScripts()
            || captureCell(*ptr.getCell()->getCell()) != cell) return false;
        const auto local = captureObjectState(ptr, cell);
        if (!local || local->kind != target.kind
            || canonicalCellId(local->baseId) != canonicalCellId(target.baseId)) return false;
        if (verifiedReplica)
        {
            if (target.kind != ObjectKind::GroundItem || target.contentFile != -1
                || local->contentFile != -1 || cell.kind != CellKind::Interior) return false;
        }
        else if (target.contentFile < 0 || objectKey(*local) != objectKey(target)) return false;

        const ObjectTransform current{local->position, local->rotation};
        const auto corrected = correctObjectTransform(cell, current, target, elapsed);
        if (!corrected) return false;
        const bool move = corrected->position != current.position;
        const bool rotate = corrected->rotation != current.rotation;
        if (!move && !rotate) return false;
        auto moved = ptr;
        if (move)
            moved = world.moveObject(ptr, ptr.getCell(),
                osg::Vec3f(corrected->position[0], corrected->position[1], corrected->position[2]), true);
        if (moved.isEmpty() || !moved.isInCell() || captureCell(*moved.getCell()->getCell()) != cell) return false;
        if (rotate)
            world.rotateObject(moved, osg::Vec3f(corrected->rotation[0], corrected->rotation[1], corrected->rotation[2]));
        return true;
    }
}
