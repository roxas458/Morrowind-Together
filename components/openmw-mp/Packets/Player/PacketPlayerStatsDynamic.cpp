#include "PacketPlayerStatsDynamic.hpp"

#include <components/openmw-mp/NetworkMessages.hpp>

using namespace mwmp;

PacketPlayerStatsDynamic::PacketPlayerStatsDynamic(RakNet::RakPeerInterface *peer) : PlayerPacket(peer)
{
    packetID = ID_PLAYER_STATS_DYNAMIC;
}

void PacketPlayerStatsDynamic::Packet(RakNet::BitStream *newBitstream, bool send)
{
    PlayerPacket::Packet(newBitstream, send);
    if (!player) { packetValid = false; return; }

    if (!RW(player->exchangeFullInfo, send)) return;

    if (player->exchangeFullInfo)
    {
        if (!RWStats(player->creatureStats.mDynamic, send)) return;
    }
    else
    {
        uint32_t count = 0;

        if (send)
            count = static_cast<uint32_t>(player->statsDynamicIndexChanges.size());

        if (!RW(count, send) || count > 3) { packetValid = false; return; }

        if (!send)
        {
            player->statsDynamicIndexChanges.clear();
            player->statsDynamicIndexChanges.resize(count);
        }

        for (auto &&statsDynamicIndex : player->statsDynamicIndexChanges)
        {
            if (!RW(statsDynamicIndex, send)) return;
            if (statsDynamicIndex >= 3)
            {
                packetValid = false;
                return;
            }
            if (!RWStat(player->creatureStats.mDynamic[statsDynamicIndex], send)) return;
        }
    }
}
