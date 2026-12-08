#pragma once
#include <components/openmw-mp/ObjectSnapshot.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
namespace mwmp
{
    static_assert(ID_MT_OBJECT_SNAPSHOT <= 255);
    constexpr unsigned maxObjectPacketBytes = 16384;
    inline bool writeObjectBatch(RakNet::BitStream& out, RakNet::RakNetGUID guid, const ObjectBatch& batch)
    {
        if (!validObjectBatch(batch)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_OBJECT_SNAPSHOT));
        out.Write(guid); out.Write(batch.sequence); writeCell(out, batch.cell);
        out.Write(static_cast<std::uint8_t>(batch.objects.size()));
        out.Write(static_cast<std::uint8_t>(batch.complete));
        for (const auto& value : batch.objects)
        {
            out.Write(value.contentFile); out.Write(value.reference); writeAppearanceId(out, value.baseId);
            out.Write(static_cast<std::uint8_t>(value.kind)); out.Write(static_cast<std::uint8_t>(value.enabled));
            out.Write(value.count);
            for (float v : value.position) out.Write(v);
            for (float v : value.rotation) out.Write(v);
            out.Write(value.scale);
            out.Write(static_cast<std::uint8_t>(value.door.present));
            if (value.door.present)
            {
                out.Write(static_cast<std::uint8_t>(value.door.teleport));
                out.Write(static_cast<std::uint8_t>(value.door.locked));
                out.Write(value.door.lockLevel);
                out.Write(static_cast<std::uint8_t>(value.door.motion));
                out.Write(value.door.angle);
            }
        }
        return out.GetNumberOfBytesUsed() <= maxObjectPacketBytes;
    }
    inline bool readObjectBatch(RakNet::BitStream& in, ObjectBatch& result)
    {
        ObjectBatch batch;
        std::uint8_t count{}, complete{};
        if (!in.Read(batch.sequence) || !readCell(in, batch.cell) || !in.Read(count)
            || count > maxObjectStates || !in.Read(complete) || complete > 1) return false;
        batch.complete = complete != 0;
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
            if (!in.Read(value.scale) || !in.Read(present) || present > 1) return false;
            value.door.present = present != 0;
            if (value.door.present)
            {
                std::uint8_t teleport{}, locked{}, motion{};
                if (!in.Read(teleport) || teleport > 1 || !in.Read(locked) || locked > 1
                    || !in.Read(value.door.lockLevel) || !in.Read(motion)
                    || !in.Read(value.door.angle)) return false;
                value.door.teleport = teleport != 0; value.door.locked = locked != 0;
                value.door.motion = static_cast<DoorMotion>(motion);
            }
            batch.objects.push_back(std::move(value));
        }
        if (in.GetNumberOfUnreadBits() != 0 || !validObjectBatch(batch)) return false;
        result = std::move(batch);
        return true;
    }
}
