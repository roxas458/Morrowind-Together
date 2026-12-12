#pragma once
#include "NativeObjectBinding.hpp"
#include "NativeContainerState.hpp"

namespace mwmp
{
    inline bool applyNativeContainer(const MWWorld::Ptr& ptr, const PlayerCell& cell, const ObjectState& target)
    {
        if (target.kind != ObjectKind::Container || !target.container.present || !target.enabled || !target.count
            || !validObjectState(cell, target) || !ordinarySharedContainer(ptr)
            || captureCell(*ptr.getCell()->getCell()) != cell) return false;
        const auto localObject = captureObjectState(ptr, cell);
        if (!localObject || objectKey(*localObject) != objectKey(target)
            || canonicalCellId(localObject->baseId) != canonicalCellId(target.baseId)) return false;
        if (localObject->container == target.container) return false;
        // Preflight every incoming base record before touching the container.
        for (const auto& [id, count] : target.container.items)
            if (!simpleContainerRecord(ESM::RefId::stringRefId(id))) return false;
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
            const auto ref = ESM::RefId::stringRefId(id);
            if (delta < 0)
            {
                if (store.remove(ref, -delta, false) != -delta) return false;
            }
            else store.add(ref, delta, false);
        }
        return captureContainerStore(store) == target.container;
    }
}
