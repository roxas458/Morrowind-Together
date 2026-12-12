#pragma once
#include <components/openmw-mp/ObjectSnapshot.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
namespace mwmp
{
    static_assert(ID_MT_OBJECT_SNAPSHOT <= 255 && ID_MT_DOOR_REQUEST <= 255);
    constexpr unsigned maxObjectPacketBytes = 49152;
    inline bool writeObjectBatch(RakNet::BitStream& out, RakNet::RakNetGUID guid, const ObjectBatch& batch, unsigned packetLimit = maxObjectPacketBytes,
        unsigned char message = ID_MT_OBJECT_SNAPSHOT)
    {
        if (!validObjectBatch(batch) || (batch.interaction != WorldInteraction::None
                && (message != ID_MT_DOOR_REQUEST || !validWorldInteraction(batch)))) return false;
        out.Write(message);
        out.Write(guid); out.Write(batch.sequence); writeCell(out, batch.cell);
        out.Write(static_cast<std::uint8_t>(batch.objects.size()));
        out.Write(batch.interaction == WorldInteraction::None ? static_cast<std::uint8_t>(batch.complete)
            : static_cast<std::uint8_t>(1 + static_cast<unsigned>(batch.interaction)));
        for (const auto& value : batch.objects)
        {
            out.Write(value.contentFile); out.Write(value.reference); writeAppearanceId(out, value.baseId);
            out.Write(static_cast<std::uint8_t>(value.kind)); out.Write(static_cast<std::uint8_t>(value.enabled));
            out.Write(value.count);
            for (float v : value.position) out.Write(v);
            for (float v : value.rotation) out.Write(v);
            out.Write(value.scale);
            out.Write(value.activationRevision);
            const auto flags = static_cast<std::uint8_t>((value.door.present ? 1 : 0)
                | (value.door.trapKnown ? 2 : 0) | (value.door.trapArmed ? 4 : 0));
            out.Write(flags);
            if (value.door.present)
            {
                out.Write(static_cast<std::uint8_t>(value.door.teleport));
                out.Write(static_cast<std::uint8_t>(value.door.locked));
                out.Write(value.door.lockLevel);
                out.Write(static_cast<std::uint8_t>(value.door.motion));
                out.Write(value.door.angle);
            }
            out.Write(static_cast<std::uint8_t>(value.container.present));
            if (value.container.present)
            {
                out.Write(static_cast<std::uint8_t>(value.container.items.size()));
                for (const auto& [id, count] : value.container.items)
                {
                    writeAppearanceId(out, id); out.Write(count);
                }
            }
        }
        return out.GetNumberOfBytesUsed() <= packetLimit;
    }
    inline bool readObjectBatch(RakNet::BitStream& in, ObjectBatch& result)
    {
        ObjectBatch batch;
        std::uint8_t count{}, complete{};
        if (!in.Read(batch.sequence) || !readCell(in, batch.cell) || !in.Read(count)
            || count > maxArchiveObjectStates || !in.Read(complete) || complete > 5) return false;
        batch.complete = complete == 1;
        if (complete >= 2) batch.interaction = static_cast<WorldInteraction>(complete - 1);
        for (unsigned i = 0; i < count; ++i)
        {
            ObjectState value;
            std::uint8_t kind{}, enabled{};
            if (!in.Read(value.contentFile) || !in.Read(value.reference) || !readAppearanceId(in, value.baseId)
                || !in.Read(kind) || !in.Read(enabled) || enabled > 1 || !in.Read(value.count)) return false;
            value.kind = static_cast<ObjectKind>(kind); value.enabled = enabled != 0;
            for (auto& v : value.position) if (!in.Read(v)) return false;
            for (auto& v : value.rotation) if (!in.Read(v)) return false;
            std::uint8_t present{};
            if (!in.Read(value.scale) || !in.Read(value.activationRevision) || !in.Read(present) || (present != 0 && present != 1 && present != 3 && present != 7)) return false;
            value.door.present = (present & 1) != 0;
            value.door.trapKnown = (present & 2) != 0;
            value.door.trapArmed = (present & 4) != 0;
            if (value.door.present)
            {
                std::uint8_t teleport{}, locked{}, motion{};
                if (!in.Read(teleport) || teleport > 1 || !in.Read(locked) || locked > 1
                    || !in.Read(value.door.lockLevel) || !in.Read(motion)
                    || !in.Read(value.door.angle)) return false;
                value.door.teleport = teleport != 0; value.door.locked = locked != 0;
                value.door.motion = static_cast<DoorMotion>(motion);
            }
            std::uint8_t containerPresent{};
            if (!in.Read(containerPresent) || containerPresent > 1) return false;
            value.container.present = containerPresent != 0;
            if (value.container.present)
            {
                std::uint8_t entries{};
                if (!in.Read(entries) || entries > maxContainerEntries) return false;
                for (unsigned j = 0; j < entries; ++j)
                {
                    std::string id; std::uint32_t quantity{};
                    if (!readAppearanceId(in, id) || !in.Read(quantity)
                        || !value.container.items.emplace(std::move(id), quantity).second) return false;
                }
            }
            batch.objects.push_back(std::move(value));
        }
        if (in.GetNumberOfUnreadBits() != 0 || !validObjectBatch(batch)
            || (batch.interaction != WorldInteraction::None && !validWorldInteraction(batch))) return false;
        result = std::move(batch);
        return true;
    }
}
