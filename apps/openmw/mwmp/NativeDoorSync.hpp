#pragma once
#include "NativeObjectBinding.hpp"
#include "../mwworld/worldimp.hpp"

namespace mwmp
{
    // Execute only ordinary, unlocked doors on the current cell owner.
    // Never execute remote scripts, keys, traps, or teleport actions.
    inline bool applyNativeDoorRequest(MWWorld::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const ObjectState& request)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || captureCell(*ptr.getCell()->getCell()) != cell
            || ptr.getType() != ESM::REC_DOOR || !validObjectState(cell, request) || !ptr.getRefData().isEnabled()
            || !ptr.getRefData().getBaseNode() || ptr.getCellRef().getCount() <= 0
            || !ptr.getCellRef().getTrap().empty() || !ptr.getClass().getScript(ptr).empty()
            || ptr.getRefData().getLuaScripts() || ptr.getRefData().isDeletedByContentFile()) return false;
        const auto local = captureObjectState(ptr, cell);
        if (!local || !sameRequestedDoor(*local, request)) return false;
        const auto desired = request.door.motion;
        if (desired != DoorMotion::Opening && desired != DoorMotion::Closing) return false;
        if (local->door.motion == desired
            || (local->door.motion == DoorMotion::Idle
                && ((desired == DoorMotion::Opening && local->door.angle >= doorMaxAngle - 0.001f)
                    || (desired == DoorMotion::Closing && local->door.angle <= 0.001f)))) return true;
        world.activateDoor(ptr, desired == DoorMotion::Opening
            ? MWWorld::DoorState::Opening : MWWorld::DoorState::Closing);
        return true;
    }

    // Routed native result: compare the owner's current reference and expected
    // lock/trap state again before mutating. Never execute a remote spell or script.
    inline bool applyNativeSecurityResult(const MWWorld::Ptr& ptr, const PlayerCell& cell,
        const ObjectState& request, WorldInteraction action)
    {
        if (!nativeSecurityObject(ptr)) return false;
        const auto local = captureObjectState(ptr, cell);
        if (!local || !sameInteractionTarget(*local, request, action)) return false;
        auto& ref = ptr.getCellRef();
        if (action == WorldInteraction::Key && ref.getKey().empty()) return false;
        if (action == WorldInteraction::Unlock || action == WorldInteraction::Key) ref.unlock();
        if (action == WorldInteraction::Disarm || action == WorldInteraction::Key) ref.setTrap(ESM::RefId());
        return true;
    }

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
        if (target.door.trapKnown && !target.door.trapArmed && nativeSecurityObject(ptr)
            && !ptr.getCellRef().getTrap().empty())
        { ptr.getCellRef().setTrap(ESM::RefId()); changed = true; }
        if (!target.door.teleport)
            changed = world.syncMtDoorAngle(ptr, target.door.angle, elapsed) || changed;
        return changed;
    }
}
