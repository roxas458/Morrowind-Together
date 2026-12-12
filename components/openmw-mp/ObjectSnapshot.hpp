#pragma once
#include <components/openmw-mp/NpcTransform.hpp>
#include <components/openmw-mp/DoorSnapshot.hpp>
#include <components/openmw-mp/ContainerSnapshot.hpp>
#include <set>
#include <tuple>

namespace mwmp
{
    inline constexpr std::int32_t sharedDropFile = -2;
    enum class ObjectKind : std::uint8_t { Door, Container, Activator, GroundItem };
    inline bool supportsGeneratedObject(ObjectKind kind)
    { return kind == ObjectKind::GroundItem || kind == ObjectKind::Activator; }
    struct ObjectState
    {
        std::int32_t contentFile = -1;
        std::uint32_t reference = 0;
        std::string baseId;
        ObjectKind kind = ObjectKind::Door;
        bool enabled = true;
        std::uint32_t count = 1;
        std::array<float, 3> position{}, rotation{};
        float scale = 1.f;
        DoorSnapshot door;
        ContainerSnapshot container;
        std::uint32_t activationRevision = 0;
        bool operator==(const ObjectState&) const = default;
    };
    constexpr unsigned maxObjectStates = 128;
    constexpr unsigned maxSharedDropsPerCell = 16;
    constexpr unsigned maxArchiveObjectStates = maxObjectStates + maxSharedDropsPerCell;
    enum class WorldInteraction : std::uint8_t { None, Unlock, Disarm, Key, Activate };
    struct ObjectBatch
    {
        std::uint32_t sequence = 0;
        PlayerCell cell;
        std::vector<ObjectState> objects;
        bool complete = false;
        WorldInteraction interaction = WorldInteraction::None;
    };
    inline bool validObjectState(const PlayerCell& cell, const ObjectState& value)
    {
        if (value.contentFile < sharedDropFile || value.contentFile >= 1000 || !value.reference
            || (value.contentFile == sharedDropFile && (value.kind != ObjectKind::GroundItem
                || !value.enabled || !value.count || std::abs(value.scale - 1.f) > 0.001f || value.activationRevision))
            || (value.contentFile == -1 && (!supportsGeneratedObject(value.kind)
                || !value.enabled || !value.count || std::abs(value.scale - 1.f) > 0.001f
                || value.activationRevision || (value.kind == ObjectKind::Activator && value.count != 1)))
            || value.baseId.empty() || value.baseId.size() > 128 || value.baseId.find('\0') != std::string::npos
            || static_cast<unsigned>(value.kind) > static_cast<unsigned>(ObjectKind::GroundItem)
            || value.count > 1000000 || !std::isfinite(value.scale) || value.scale < 0.01f || value.scale > 100.f
            || !npcPositionInCell(cell, value.position)) return false;
        for (auto v : value.rotation) if (!std::isfinite(v) || std::abs(v) > 1000.f) return false;
        if (value.kind == ObjectKind::GroundItem && (value.count > maxContainerItemCount
            || (value.contentFile == sharedDropFile && !decodeItemInstance(value.baseId)))) return false;
        if (value.activationRevision && value.kind != ObjectKind::Activator) return false;
        const bool containerLock = value.kind == ObjectKind::Container && !value.door.teleport
            && value.door.motion == DoorMotion::Idle && value.door.angle == 0.f;
        return validDoorSnapshot(value.door) && (!value.door.present || value.kind == ObjectKind::Door || containerLock)
            && validContainerSnapshot(value.container) && (!value.container.present || value.kind == ObjectKind::Container);
    }
    inline bool validObjectBatch(const ObjectBatch& batch)
    {
        if (!batch.sequence || !validCell(batch.cell) || batch.cell.kind == CellKind::Unavailable
            || batch.objects.size() > maxArchiveObjectStates
            || batch.interaction > WorldInteraction::Activate
            || (batch.interaction != WorldInteraction::None && (batch.complete || batch.objects.size() != 1))) return false;
        unsigned shared = 0, native = 0;
        std::set<std::pair<std::int32_t, std::uint32_t>> ids;
        unsigned containerBytes = 0;
        for (const auto& value : batch.objects)
        {
            if (!validObjectState(batch.cell, value) || !ids.emplace(value.contentFile, value.reference).second)
                return false;
            if (value.contentFile == sharedDropFile) { if (++shared > maxSharedDropsPerCell) return false; }
            else if (++native > maxObjectStates) return false;
            containerBytes += containerPayloadBytes(value.container);
            if (containerBytes > maxContainerBatchBytes) return false;
        }
        return true;
    }
    // A door request carries identity and intent only. Never copy the guest's
    // position, lock level, count or arbitrary transform into the world.
    inline bool ordinaryDoor(const ObjectState& value)
    {
        return value.kind == ObjectKind::Door && value.contentFile >= 0
            && value.enabled && value.count && value.door.present
            && !value.door.teleport && !value.door.locked && !value.door.trapArmed;
    }
    inline bool validDoorRequest(const ObjectBatch& batch)
    {
        return validObjectBatch(batch) && batch.interaction == WorldInteraction::None && !batch.complete && batch.objects.size() == 1
            && ordinaryDoor(batch.objects.front())
            && (batch.objects.front().door.motion == DoorMotion::Opening
                || batch.objects.front().door.motion == DoorMotion::Closing);
    }
    inline bool sameRequestedDoor(const ObjectState& known, const ObjectState& request)
    {
        return ordinaryDoor(known) && ordinaryDoor(request)
            && known.contentFile == request.contentFile && known.reference == request.reference
            && canonicalCellId(known.baseId) == canonicalCellId(request.baseId);
    }
    inline bool interactionEligible(const ObjectState& value, WorldInteraction action)
    {
        if (value.contentFile < 0 || !value.enabled || !value.count) return false;
        if (action == WorldInteraction::Activate) return value.kind == ObjectKind::Activator;
        if ((value.kind != ObjectKind::Door && value.kind != ObjectKind::Container)
            || !value.door.present || !value.door.trapKnown) return false;
        if (action == WorldInteraction::Unlock) return value.door.locked && value.door.lockLevel > 0;
        if (action == WorldInteraction::Key) return value.door.locked;
        return action == WorldInteraction::Disarm && value.door.trapArmed;
    }
    inline bool sameInteractionTarget(const ObjectState& known, const ObjectState& requested, WorldInteraction action)
    {
        if (!interactionEligible(known, action) || !interactionEligible(requested, action)
            || known.contentFile != requested.contentFile || known.reference != requested.reference
            || known.kind != requested.kind || canonicalCellId(known.baseId) != canonicalCellId(requested.baseId)) return false;
        if (action == WorldInteraction::Activate) return known.activationRevision == requested.activationRevision;
        return known.door.locked == requested.door.locked && known.door.lockLevel == requested.door.lockLevel
            && known.door.trapArmed == requested.door.trapArmed && known.door.teleport == requested.door.teleport;
    }
    inline bool validWorldInteraction(const ObjectBatch& batch)
    {
        return validObjectBatch(batch) && batch.interaction != WorldInteraction::None
            && interactionEligible(batch.objects.front(), batch.interaction) && !batch.objects.front().container.present;
    }
    inline bool validObjectRequest(const ObjectBatch& batch)
    { return validDoorRequest(batch) || validWorldInteraction(batch); }
    inline constexpr auto objectLeaseTimeout = std::chrono::seconds(3);
    inline bool objectLeaseFresh(std::chrono::steady_clock::time_point stamp, std::chrono::steady_clock::time_point now)
    { return now >= stamp && now - stamp < objectLeaseTimeout; }
}
