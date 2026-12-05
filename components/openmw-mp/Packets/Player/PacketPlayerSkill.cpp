#include "PacketPlayerSkill.hpp"

#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/esm/creaturestats.hpp>

using namespace mwmp;

PacketPlayerSkill::PacketPlayerSkill(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_PLAYER_SKILL;
}

void PacketPlayerSkill::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);
    if (!player) { packetValid = false; return; }

    if (!RW(player->exchangeFullInfo, send)) return;

    if (player->exchangeFullInfo)
    {
        if (!RWStats(player->npcStats.mSkills, send)) return;
    }
    else
    {
        uint32_t count = 0;

        if (send)
            count = static_cast<uint32_t>(player->skillIndexChanges.size());

        if (!RW(count, send) || count > 27) { packetValid = false; return; }

        if (!send)
        {
            player->skillIndexChanges.clear();
            player->skillIndexChanges.resize(count);
        }

        for (auto &&skillId : player->skillIndexChanges)
        {
            if (!RW(skillId, send)) return;
            if (skillId >= 27)
            {
                packetValid = false;
                return;
            }
            if (!RWStat(player->npcStats.mSkills[skillId], send)) return;
        }
    }
}
