#pragma once
#include <components/openmw-mp/RegionalWeather.hpp>
#include <components/openmw-mp/WorldRecovery.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_WORLD_REPLAY_ACK <= 255);
    inline constexpr unsigned maxWorldReplayPacketBytes = 64;
    inline bool writeWorldReplay(RakNet::BitStream& out, RakNet::RakNetGUID server, const WorldReplay& v, bool acknowledgement = false)
    {
        if (!validWorldReplay(v)) return false;
        out.Write(static_cast<unsigned char>(acknowledgement ? ID_MT_WORLD_REPLAY_ACK : ID_MT_WORLD_REPLAY)); out.Write(server);
        out.Write(static_cast<unsigned char>(v.recovered));
        out.Write(v.worldRevision); out.Write(v.globalRevision); out.Write(v.regions); out.Write(v.cells); out.Write(v.questRevision);
        return true;
    }
    inline bool readWorldReplay(RakNet::BitStream& in, WorldReplay& result)
    {
        WorldReplay v; unsigned char recovered{};
        if (!in.Read(recovered) || recovered > 1 || !in.Read(v.worldRevision) || !in.Read(v.globalRevision)
            || !in.Read(v.regions) || !in.Read(v.cells) || !in.Read(v.questRevision) || in.GetNumberOfUnreadBits() || !validWorldReplay(v)) return false;
        v.recovered = recovered != 0;
        result = v; return true;
    }
}
