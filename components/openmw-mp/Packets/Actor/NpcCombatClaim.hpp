#pragma once
#include <components/openmw-mp/NpcCombatClaim.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_NPC_COMBAT_ACK <= 255);
    inline constexpr unsigned maxNpcCombatClaimBytes = 512;
    inline bool writeNpcCombatClaim(RakNet::BitStream& out, RakNet::RakNetGUID sender,
        const NpcCombatClaim& claim, std::uint32_t seed = 0, bool ack = false)
    {
        if (!validNpcCombatClaim(claim) || (ack && !seed)) return false;
        out.Write(static_cast<unsigned char>(ack ? ID_MT_NPC_COMBAT_ACK
            : seed ? ID_MT_NPC_COMBAT_GRANT : ID_MT_NPC_COMBAT_REQUEST));
        out.Write(sender); out.Write(claim.sequence); out.Write(claim.previousOwner);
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
