#pragma once
#include "NativeObjectBinding.hpp"
#include <components/openmw-mp/ObjectActivation.hpp>
#include "../mwbase/world.hpp"

namespace mwmp
{
    inline bool applyNativeActivatorRequest(MWBase::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const ObjectState& request)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || ptr.getType() != ESM::REC_ACTI
            || !ptr.getClass().getScript(ptr).empty() || ptr.getRefData().getLuaScripts()) return false;
        const auto local = captureObjectState(ptr, cell);
        return local && sameInteractionTarget(*local, request, WorldInteraction::Activate)
            && world.mtRecordActivatorUse(ptr); // event only: do not run the owner's player-context scripts
    }

    inline bool applyNativeActivatorState(MWBase::World& world, const MWWorld::Ptr& ptr,
        const PlayerCell& cell, const ObjectState& target)
    {
        if (target.kind != ObjectKind::Activator || target.contentFile < 0 || !target.count
            || !validObjectState(cell, target) || ptr.isEmpty() || !ptr.isInCell()
            || ptr.getType() != ESM::REC_ACTI || ptr.getCellRef().getCount() <= 0
            || ptr.getRefData().isDeletedByContentFile() || !ptr.getClass().getScript(ptr).empty()
            || ptr.getRefData().getLuaScripts() || captureCell(*ptr.getCell()->getCell()) != cell) return false;
        const auto local = captureObjectState(ptr, cell);
        if (!local || objectKey(*local) != objectKey(target)
            || canonicalCellId(local->baseId) != canonicalCellId(target.baseId)
            || local->enabled == target.enabled) return false;
        if (target.enabled) world.enable(ptr);
        else world.disable(ptr);
        return true;
    }
}
