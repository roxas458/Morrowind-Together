#pragma once
#include <components/openmw-mp/NpcSnapshot.hpp>
#include <components/openmw-mp/NpcTransform.hpp>
#include <components/openmw-mp/Packets/Actor/NpcStatistics.hpp>
#include <components/openmw-mp/Packets/Actor/NpcCombat.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
#include <set>

namespace mwmp
{
    static_assert(ID_MT_NPC_SNAPSHOT <= 255);
    constexpr unsigned maxNpcPacketBytes = 24576;
    inline bool validNpcState(const NpcState& actor)
    {
        if (actor.contentFile < -1 || actor.contentFile >= 1000 || !actor.reference
            || actor.baseId.empty() || actor.baseId.size() > 128 || actor.baseId.find('\0') != std::string::npos
            || static_cast<unsigned>(actor.motion) >= motionNames.size()
            || !std::isfinite(actor.motionSpeed) || actor.motionSpeed < 0.1f || actor.motionSpeed > 4.f) return false;
        for (float f : actor.position) if (!std::isfinite(f) || std::abs(f) > 1e8f) return false;
        for (float f : actor.rotation) if (!std::isfinite(f) || std::abs(f) > 1000.f) return false;
        return validNpcStatistics(actor.statistics) && validNpcCombat(actor.combat);
    }
    inline bool validNpcBatch(const NpcBatch& value)
    {
        if (!value.sequence || !validCell(value.cell) || value.cell.kind == CellKind::Unavailable
            || value.actors.size() > maxNpcStates) return false;
        std::set<std::pair<std::int32_t, std::uint32_t>> ids;
        for (const auto& actor : value.actors)
            if (!validNpcState(actor) || !npcPositionInCell(value.cell, actor.position)
                || (actor.contentFile == -1 && value.cell.kind != CellKind::Interior)
                || !ids.emplace(actor.contentFile, actor.reference).second) return false;
        return true;
    }
    inline bool writeNpcBatch(RakNet::BitStream& out, RakNet::RakNetGUID guid, const NpcBatch& value)
    {
        if (!validNpcBatch(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_NPC_SNAPSHOT));
        out.Write(guid);
        out.Write(value.sequence);
        writeCell(out, value.cell);
        out.Write(static_cast<std::uint8_t>(value.actors.size()));
        out.Write(static_cast<std::uint8_t>(value.complete ? 1 : 0));
        for (const auto& actor : value.actors)
        {
            out.Write(actor.contentFile); out.Write(actor.reference);
            writeAppearanceId(out, actor.baseId);
            for (float f : actor.position) out.Write(f);
            for (float f : actor.rotation) out.Write(f);
            out.Write(static_cast<std::uint8_t>(actor.motion));
            out.Write(actor.motionSpeed);
            writeNpcStatistics(out, actor.statistics);
            writeNpcCombat(out, actor.combat);
        }
        return true;
    }
    inline bool readNpcBatch(RakNet::BitStream& in, NpcBatch& result)
    {
        NpcBatch value;
        std::uint8_t count{}, complete{};
        if (!in.Read(value.sequence) || !readCell(in, value.cell) || !in.Read(count) || count > maxNpcStates
            || !in.Read(complete) || complete > 1) return false;
        value.complete = complete != 0;
        for (unsigned i = 0; i < count; ++i)
        {
            NpcState actor;
            std::uint8_t motion{};
            if (!in.Read(actor.contentFile) || !in.Read(actor.reference) || !readAppearanceId(in, actor.baseId)) return false;
            for (float& f : actor.position) if (!in.Read(f)) return false;
            for (float& f : actor.rotation) if (!in.Read(f)) return false;
            if (!in.Read(motion) || !in.Read(actor.motionSpeed) || !readNpcStatistics(in, actor.statistics)
                || !readNpcCombat(in, actor.combat)) return false;
            actor.motion = static_cast<MotionGroup>(motion);
            value.actors.push_back(std::move(actor));
        }
        if (in.GetNumberOfUnreadBits() != 0 || !validNpcBatch(value)) return false;
        result = std::move(value);
        return true;
    }
}
