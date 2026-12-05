#include "PacketPlayerAttribute.hpp"

#include <components/openmw-mp/NetworkMessages.hpp>

using namespace mwmp;

PacketPlayerAttribute::PacketPlayerAttribute(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_PLAYER_ATTRIBUTE;
}

void PacketPlayerAttribute::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);
    if (!player) { packetValid = false; return; }

    if (!RW(player->exchangeFullInfo, send)) return;

    if (player->exchangeFullInfo)
    {
        if (!RWStats(player->creatureStats.mAttributes, send)) return;
        for (auto &increase : player->npcStats.mSkillIncrease)
            if (!RW(increase, send)) return;
    }
    else
    {
        uint32_t count = 0;

        if (send)
            count = static_cast<uint32_t>(player->attributeIndexChanges.size());

        if (!RW(count, send) || count > 8) { packetValid = false; return; }

        if (!send)
        {
            player->attributeIndexChanges.clear();
            player->attributeIndexChanges.resize(count);
        }

        for (auto &&attributeIndex : player->attributeIndexChanges)
        {
            if (!RW(attributeIndex, send)) return;

            if (attributeIndex >= 8)
            {
                packetValid = false;
                return;
            }

            if (!RWStat(player->creatureStats.mAttributes[attributeIndex], send)) return;
            if (!RW(player->npcStats.mSkillIncrease[attributeIndex], send)) return;
        }
    }
}
