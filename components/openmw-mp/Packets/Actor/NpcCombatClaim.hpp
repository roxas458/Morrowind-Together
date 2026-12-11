#pragma once
#include <components/openmw-mp/NpcCombatClaim.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    enum class CombatMessage : std::uint8_t { Request = 0, Grant = 1, Ack = 2 };
    static_assert(ID_MT_NPC_COMBAT <= 255);
    inline bool readCombatMessage(RakNet::BitStream& in, CombatMessage& mode)
    {
        std::uint8_t value{};
        if (!in.Read(value) || value > static_cast<std::uint8_t>(CombatMessage::Ack)) return false;
        mode = static_cast<CombatMessage>(value);
        return true;
    }
    inline constexpr unsigned maxNpcCombatClaimBytes = 512;
    inline bool writeNpcCombatClaim(RakNet::BitStream& out, RakNet::RakNetGUID sender,
        const NpcCombatClaim& claim, std::uint32_t seed = 0, bool ack = false)
    {
        if (!validNpcCombatClaim(claim) || (ack && !seed)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_NPC_COMBAT));
        out.Write(sender);
        out.Write(static_cast<std::uint8_t>(ack ? CombatMessage::Ack : seed ? CombatMessage::Grant : CombatMessage::Request));
        out.Write(claim.sequence); out.Write(claim.previousOwner);
        writeCell(out, claim.cell); out.Write(claim.contentFile); out.Write(claim.reference);
        writeAppearanceId(out, claim.baseId); out.Write(seed);
        return out.GetNumberOfBytesUsed() <= maxNpcCombatClaimBytes;
    }
    inline bool readNpcCombatClaim(RakNet::BitStream& in, NpcCombatClaim& claim,
        std::uint32_t& seed)
    {
        return in.Read(claim.sequence) && in.Read(claim.previousOwner)
            && readCell(in, claim.cell) && in.Read(claim.contentFile) && in.Read(claim.reference)
            && readAppearanceId(in, claim.baseId) && in.Read(seed)
            && in.GetNumberOfUnreadBits() == 0 && validNpcCombatClaim(claim);
    }
}
