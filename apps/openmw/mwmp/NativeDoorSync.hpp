#pragma once
#include "NativeObjectBinding.hpp"
#include "../mwworld/worldimp.hpp"

namespace mwmp
{
    // Apply only explicit door metadata; no activation, trap, key or teleport action.
    inline bool applyNativeDoor(MWWorld::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const ObjectState& target, float elapsed)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || target.kind != ObjectKind::Door
            || !target.door.present || !validObjectState(cell, target)
            || captureCell(*ptr.getCell()->getCell()) != cell
            || !ptr.getRefData().isEnabled() || !target.enabled || !target.count
            || ptr.getCellRef().getCount() <= 0 || !ptr.getClass().getScript(ptr).empty()
            || ptr.getRefData().getLuaScripts() || ptr.getRefData().isDeletedByContentFile()) return false;
        const auto local = captureObjectState(ptr, cell);
        if (!local || !local->door.present || local->kind != ObjectKind::Door
            || objectKey(*local) != objectKey(target)
            || canonicalCellId(local->baseId) != canonicalCellId(target.baseId)
            || local->door.teleport != target.door.teleport) return false;
        bool changed = false;
        // Keep exact signed native lock level and independent lock flag; do not call unlock twice.
        if (local->door.lockLevel != target.door.lockLevel || local->door.locked != target.door.locked)
        {
            ptr.getCellRef().setLockLevel(target.door.lockLevel);
            ptr.getCellRef().setLocked(target.door.locked);
            changed = true;
        }
        if (!target.door.teleport)
            changed = world.syncMtDoorAngle(ptr, target.door.angle, elapsed) || changed;
        return changed;
    }
}
