#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Packets/Actor/NpcCombat.hpp>
#include <BitStream.h>
#include <RakNetTypes.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

namespace mwmp
{
    // Transitional player-state protocol. Deliberately separate from the
    // old ID_PLAYER_POSITION processor until its engine hooks are migrated.
    static_assert(ID_MT_PLAYER_LEAVE <= 255);
    constexpr unsigned maxSnapshotBytes = 4096;
    inline bool validAppearance(const PlayerAppearance& value)
    {
        const auto validId = [](const std::string& id) {
            return id.size() <= 128 && id.find('\0') == std::string::npos;
        };
        if (!std::isfinite(value.scale) || value.scale < 0.01f || value.scale > 100.f || !validId(value.race) || !validId(value.head) || !validId(value.hair)) return false;
        for (const auto& id : value.equipment)
            if (!validId(id) || (id.starts_with(itemVariantPrefix) && !decodeItemInstance(id))) return false;
        return true;
    }

    inline void writeAppearanceId(RakNet::BitStream& out, const std::string& id)
    {
        out.Write(static_cast<std::uint16_t>(id.size()));
        for (unsigned char c : id) out.Write(c);
    }

    inline bool readAppearanceId(RakNet::BitStream& in, std::string& id)
    {
        std::uint16_t size{};
        if (!in.Read(size) || size > 128) return false;
        id.clear();
        id.reserve(size);
        for (unsigned i = 0; i < size; ++i)
        {
            unsigned char c{};
            if (!in.Read(c) || c == 0) return false;
            id.push_back(static_cast<char>(c));
        }
        return true;
    }

    inline bool validMotion(const PlayerMotion& value)
    {
        if ((value.grounded && !groundMotion(value.group)) || static_cast<unsigned>(value.group) >= motionNames.size()
            || !std::isfinite(value.speed) || value.speed < 0.1f || value.speed > 4.f)
            return false;
        for (float angle : {value.headYaw, value.headPitch, value.upperBodyYaw, value.legsYaw, value.bodyPitch})
            if (!std::isfinite(angle) || std::abs(angle) > 3.142f) return false;
        return validNpcCombat(value.combat);
    }

    inline void writeCell(RakNet::BitStream& out, const PlayerCell& cell)
    {
        out.Write(static_cast<std::uint8_t>(cell.kind));
        out.Write(static_cast<std::uint16_t>(cell.id.size()));
        for (unsigned char c : cell.id) out.Write(c);
        out.Write(cell.x); out.Write(cell.y);
    }

    inline bool readCell(RakNet::BitStream& in, PlayerCell& result)
    {
        PlayerCell next;
        std::uint8_t kind{};
        std::uint16_t size{};
        if (!in.Read(kind) || kind > static_cast<unsigned>(CellKind::Exterior)
            || !in.Read(size) || size > 256) return false;
        next.kind = static_cast<CellKind>(kind);
        next.id.reserve(size);
        for (unsigned i = 0; i < size; ++i)
        {
            unsigned char c{};
            if (!in.Read(c) || c == 0) return false;
            next.id.push_back(static_cast<char>(c));
        }
        if (!in.Read(next.x) || !in.Read(next.y) || !validCell(next)) return false;
        result = std::move(next);
        return true;
    }

    inline bool validSnapshot(const PlayerSnapshot& value)
    {
        if (!value.sequence || !validCell(value.cell)) return false;
        for (float f : value.position)
            if (!std::isfinite(f) || std::abs(f) > 1e8f) return false;
        for (float f : value.rotation)
            if (!std::isfinite(f) || std::abs(f) > 1000.f) return false;
        return validAppearance(value.appearance) && validMotion(value.motion);
    }

    inline bool writeSnapshot(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerSnapshot& value)
    {
        if (!validSnapshot(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_SNAPSHOT));
        out.Write(guid);
        out.Write(value.sequence);
        writeCell(out, value.cell);
        for (float f : value.position) out.Write(f);
        for (float f : value.rotation) out.Write(f);
        const auto& appearance = value.appearance;
        out.Write(static_cast<std::uint8_t>(appearance.male ? 1 : 0));
        out.Write(appearance.scale);
        writeAppearanceId(out, appearance.race);
        writeAppearanceId(out, appearance.head);
        writeAppearanceId(out, appearance.hair);
        for (const auto& id : appearance.equipment) writeAppearanceId(out, id);
        out.Write(static_cast<std::uint8_t>((appearance.rightHandShown ? 1 : 0) | (appearance.leftHandShown ? 2 : 0)));
        const auto& motion = value.motion;
        out.Write(static_cast<std::uint8_t>(static_cast<unsigned>(motion.group) | (motion.grounded ? groundedMotionBit : 0)));
        out.Write(motion.speed);
        out.Write(motion.headYaw); out.Write(motion.headPitch);
        out.Write(motion.upperBodyYaw); out.Write(motion.legsYaw); out.Write(motion.bodyPitch);
        writeNpcCombat(out, motion.combat);
        return out.GetNumberOfBytesUsed() <= maxSnapshotBytes;
    }

    inline bool readSnapshot(RakNet::BitStream& in, PlayerSnapshot& result)
    {
        PlayerSnapshot value;
        if (!in.Read(value.sequence) || !readCell(in, value.cell)) return false;
        for (float& f : value.position) if (!in.Read(f)) return false;
        for (float& f : value.rotation) if (!in.Read(f)) return false;
        std::uint8_t male{};
        auto& appearance = value.appearance;
        if (!in.Read(male) || male > 1 || !in.Read(appearance.scale) || !readAppearanceId(in, appearance.race)
            || !readAppearanceId(in, appearance.head) || !readAppearanceId(in, appearance.hair)) return false;
        appearance.male = male != 0;
        for (auto& id : appearance.equipment) if (!readAppearanceId(in, id)) return false;
        std::uint8_t visibility{};
        if (!in.Read(visibility) || visibility > 3) return false;
        appearance.rightHandShown = (visibility & 1) != 0;
        appearance.leftHandShown = (visibility & 2) != 0;
        auto& motion = value.motion;
        std::uint8_t group{};
        if (!in.Read(group) || !in.Read(motion.speed) || !in.Read(motion.headYaw) || !in.Read(motion.headPitch)
            || !in.Read(motion.upperBodyYaw) || !in.Read(motion.legsYaw) || !in.Read(motion.bodyPitch)) return false;
        motion.grounded = (group & groundedMotionBit) != 0;
        motion.group = static_cast<MotionGroup>(group & ~groundedMotionBit);
        if (!readNpcCombat(in, motion.combat) || in.GetNumberOfUnreadBits() != 0 || !validSnapshot(value)) return false;
        result = std::move(value);
        return true;
    }
}
