#pragma once
#include "PlayerCellCapture.hpp"
#include "NativeContainerState.hpp"
#include <components/openmw-mp/ObjectSnapshot.hpp>
#include <components/openmw-mp/ObjectStability.hpp>
#include "../mwworld/refdata.hpp"
#include "../mwworld/cellref.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/doorstate.hpp"
#include "../mwbase/world.hpp"
#include <optional>

namespace mwmp
{
    inline std::optional<ObjectKind> nativeObjectKind(const MWWorld::Ptr& ptr)
    {
        switch (ptr.getType())
        {
            case ESM::REC_DOOR: return ObjectKind::Door;
            case ESM::REC_CONT: return ObjectKind::Container;
            case ESM::REC_ACTI: return ObjectKind::Activator;
            case ESM::REC_ALCH:
            case ESM::REC_INGR:
            case ESM::REC_MISC:
            case ESM::REC_BOOK:
            case ESM::REC_CLOT:
            case ESM::REC_APPA:
            case ESM::REC_WEAP:
            case ESM::REC_ARMO:
            case ESM::REC_LOCK:
            case ESM::REC_PROB:
            case ESM::REC_REPA:
                if (simpleContainerItem(ptr) && (ptr.getCellRef().hasContentFile()
                    || std::abs(ptr.getCellRef().getScale() - 1.f) <= 0.001f)
                    && !ptr.getRefData().isDeletedByContentFile()) return ObjectKind::GroundItem;
                return std::nullopt;
            default: return std::nullopt;
        }
    }

    inline bool eligibleGeneratedActivator(const MWWorld::ConstPtr& ptr)
    {
        if (ptr.isEmpty() || ptr.getType() != ESM::REC_ACTI
            || !ptr.getCellRef().getRefId().is<ESM::StringRefId>()
            || !ptr.getClass().getScript(ptr).empty() || ptr.getRefData().getLuaScripts()
            || ptr.getRefData().getCustomData() || ptr.getRefData().isDeletedByContentFile()
            || !ptr.getCellRef().getOwner().empty() || !ptr.getCellRef().getFaction().empty()
            || !ptr.getCellRef().getGlobalVariable().empty()) return false;
        return MWBase::Environment::get().getESMStore()->findStatic(ptr.getCellRef().getRefId()) == ESM::REC_ACTI;
    }

    inline bool eligibleGeneratedObject(const MWWorld::Ptr& ptr, ObjectKind kind)
    {
        const auto ref = ptr.getCellRef().getRefNum();
        return ref.mContentFile == -1 && ref.mIndex && supportsGeneratedObject(kind)
            && ptr.getRefData().isEnabled() && ptr.getCellRef().getCount(false) > 0
            && std::abs(ptr.getCellRef().getScale() - 1.f) <= 0.001f
            && (kind != ObjectKind::Activator || (ptr.getCellRef().getCount(false) == 1
                && eligibleGeneratedActivator(ptr)));
    }

    inline bool nativeSecurityObject(const MWWorld::Ptr& ptr)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || !ptr.getCellRef().hasContentFile()
            || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0
            || ptr.getRefData().isDeletedByContentFile() || !ptr.getClass().getScript(ptr).empty()
            || ptr.getRefData().getLuaScripts()) return false;
        if (ptr.getType() == ESM::REC_CONT) return shareableContainerLock(ptr);
        const auto& ref = ptr.getCellRef();
        return ptr.getType() == ESM::REC_DOOR && ref.getOwner().empty()
            && ref.getFaction().empty() && ref.getGlobalVariable().empty();
    }

    inline std::optional<ObjectState> captureObjectState(const MWWorld::Ptr& ptr, const PlayerCell& cell)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || captureCell(*ptr.getCell()->getCell()) != cell) return std::nullopt;
        const auto kind = nativeObjectKind(ptr);
        const auto ref = ptr.getCellRef().getRefNum();
        const auto base = ptr.getCellRef().getRefId();
        if (!kind || !base.is<ESM::StringRefId>()) return std::nullopt;
        if (!ref.hasContentFile() && !eligibleGeneratedObject(ptr, *kind)) return std::nullopt;
        const auto& pos = ptr.getRefData().getPosition();
        ObjectState value{ref.mContentFile, ref.mIndex, std::string(base.getRefIdString()), *kind,
            ptr.getRefData().isEnabled(), static_cast<std::uint32_t>(std::max(0, ptr.getCellRef().getCount())),
            {pos.pos[0], pos.pos[1], pos.pos[2]}, {pos.rot[0], pos.rot[1], pos.rot[2]}, ptr.getCellRef().getScale()};
        if (*kind == ObjectKind::Door)
        {
            value.door.present = true;
            value.door.teleport = ptr.getCellRef().getTeleport();
            value.door.locked = ptr.getCellRef().isLocked();
            value.door.lockLevel = ptr.getCellRef().getLockLevel();
            if (!value.door.teleport)
            {
                const auto angle = pos.rot[2] - ptr.getCellRef().getPosition().rot[2];
                if (!std::isfinite(angle) || angle < -0.005f || angle > doorMaxAngle + 0.005f)
                    value.door = {}; // Scripted/nonstandard rotations are not synchronized as doors.
                else
                {
                    value.door.angle = std::clamp(angle, 0.f, doorMaxAngle);
                    switch (ptr.getClass().getDoorState(ptr))
                    {
                        case MWWorld::DoorState::Opening: value.door.motion = DoorMotion::Opening; break;
                        case MWWorld::DoorState::Closing: value.door.motion = DoorMotion::Closing; break;
                        default: value.door.motion = DoorMotion::Idle; break;
                    }
                }
            }
        }
        if (*kind == ObjectKind::GroundItem && ptr.getCellRef().getCount(false) < 0) return std::nullopt;
        if (*kind == ObjectKind::Container)
        {
            value.container = captureNativeContainer(ptr);
            if (shareableContainerLock(ptr))
            {
                value.door.present = true;
                value.door.locked = ptr.getCellRef().isLocked();
                value.door.lockLevel = ptr.getCellRef().getLockLevel();
            }
        }
        if (value.door.present && nativeSecurityObject(ptr))
        {
            value.door.trapKnown = true;
            value.door.trapArmed = !ptr.getCellRef().getTrap().empty();
        }
        if (*kind == ObjectKind::Activator && ref.hasContentFile())
            value.activationRevision = MWBase::Environment::get().getWorld()->mtActivatorRevision(ptr);
        if (!validObjectState(cell, value)) return std::nullopt;
        return value;
    }

    // Capture native ESM3 objects; only the acknowledged cell owner may seed
    // previously unresolved, eligible leveled loot. Limit initializations per pass.
    template<class IsReplica>
    inline std::vector<ObjectState> captureObjects(MWWorld::CellStore* store, bool& complete, IsReplica&& isReplica,
        bool seedLeveledLoot = false)
    {
        complete = false;
        std::vector<ObjectState> objects;
        if (!store) return objects;
        const auto cell = captureCell(*store->getCell());
        if (!validCell(cell) || cell.kind == CellKind::Unavailable) return objects;
        bool incomplete = false;
        unsigned seedBudget = 4;
        std::set<std::pair<std::int32_t, std::uint32_t>> ids;
        const bool visited = store->forEach([&](const MWWorld::Ptr& ptr) {
            if (isReplica(ptr)) return true;
            const auto kind = nativeObjectKind(ptr);
            if (!kind) return true;
            if (!ptr.getCellRef().hasContentFile() && !eligibleGeneratedObject(ptr, *kind)) return true;
            if (seedLeveledLoot && seedBudget && *kind == ObjectKind::Container
                && ordinarySharedContainer(ptr) && hasLeveledLoot(ptr))
            {
                auto& contents = ptr.getClass().getContainerStore(ptr);
                if (!contents.isResolved() && !contents.getContListener())
                {
                    --seedBudget;
                    contents.resolve();
                }
            }
            auto value = captureObjectState(ptr, cell);
            if (!value || !ids.emplace(value->contentFile, value->reference).second)
            { incomplete = true; return true; }
            if (!retainObjectCapture(objects, std::move(*value))) incomplete = true;
            return true;
        }, true);
        // Already sorted by deterministic capture priority and identity.
        unsigned containerBytes = 0;
        for (auto& value : objects)
        {
            const auto bytes = containerPayloadBytes(value.container);
            if (containerBytes + bytes > maxContainerBatchBytes)
            {
                value.container = {};
                incomplete = true; // A dropped payload is not a complete observation.
            }
            else containerBytes += bytes;
        }
        complete = visited && !incomplete;
        return objects;
    }
}
