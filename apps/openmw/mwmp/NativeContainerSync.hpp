#pragma once
#include "NativeObjectBinding.hpp"
#include "NativeContainerState.hpp"

namespace mwmp
{
    // Only the owner executes native unlocking; remote peers mirror the result.
    // Lock state is not an instruction to run scripts, consume keys or trigger traps.
    inline bool applyNativeContainerLock(const MWWorld::Ptr& ptr, const PlayerCell& cell, const ObjectState& target)
    {
        if (target.kind != ObjectKind::Container || !target.door.present || !target.enabled || !target.count
            || !validObjectState(cell, target) || !shareableContainerLock(ptr)
            || captureCell(*ptr.getCell()->getCell()) != cell) return false;
        const auto refNum = ptr.getCellRef().getRefNum();
        if (ObjectKey{refNum.mContentFile, refNum.mIndex} != objectKey(target)
            || canonicalCellId(ptr.getCellRef().getRefId().toString()) != canonicalCellId(target.baseId)) return false;
        auto& ref = ptr.getCellRef();
        bool changed = false;
        if (ref.isLocked() != target.door.locked || ref.getLockLevel() != target.door.lockLevel)
        {
            ref.setLockLevel(target.door.lockLevel);
            ref.setLocked(target.door.locked);
            changed = true;
        }
        if (target.door.trapKnown && !target.door.trapArmed && !ref.getTrap().empty())
        { ref.setTrap(ESM::RefId()); changed = true; }
        return changed;
    }

    inline bool applyNativeContainer(const MWWorld::Ptr& ptr, const PlayerCell& cell, const ObjectState& target)
    {
        if (target.kind != ObjectKind::Container || !target.container.present || !target.enabled || !target.count
            || !validObjectState(cell, target) || !shareableContainerLock(ptr)
            || captureCell(*ptr.getCell()->getCell()) != cell) return false;
        const auto localObject = captureObjectState(ptr, cell);
        if (!localObject || objectKey(*localObject) != objectKey(target)
            || canonicalCellId(localObject->baseId) != canonicalCellId(target.baseId)) return false;
        if (localObject->container == target.container) return false;
        // Preflight every incoming base record before touching the container.
        for (const auto& [id, count] : target.container.items)
            if (!preflightNativeStack(id)) return false;
        auto& store = ptr.getClass().getContainerStore(ptr);
        if (store.getContListener()) return false;
        const auto beforeResolve = captureContainerStore(store);
        if (!beforeResolve.present) return false;
        if (!store.isResolved()) store.resolve(); // only deterministic, preflighted base lists
        const auto local = captureContainerStore(store);
        const auto plan = planContainerDelta(local, target.container);
        if (!plan || plan->empty()) return false;
        // Reconcile absolute quantities, never add the whole snapshot on every packet.
        for (const auto& [id, delta] : *plan)
        {
            if (delta < 0)
            {
                if (removeNativeStack(store, id, -delta) != -delta) return false;
            }
            else if (!addNativeStack(store, id, delta)) return false;
        }
        return captureContainerStore(store) == target.container;
    }
}
