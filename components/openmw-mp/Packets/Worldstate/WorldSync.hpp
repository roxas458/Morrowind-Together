#pragma once
#include <components/openmw-mp/WorldSync.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_WORLD_STATE <= 255);
    inline constexpr unsigned maxWorldPacketBytes = 128;
    inline void writeWorldValues(RakNet::BitStream& out, const WorldValues& v)
    {
        out.Write(v.daysPassed); out.Write(v.hour); out.Write(v.timeScale);
        out.Write(v.weather); out.Write(v.nextWeather); out.Write(v.weatherTransition);
    }
    inline bool readWorldValues(RakNet::BitStream& in, WorldValues& v)
    {
        return in.Read(v.daysPassed) && in.Read(v.hour) && in.Read(v.timeScale)
            && in.Read(v.weather) && in.Read(v.nextWeather) && in.Read(v.weatherTransition)
            && validWorldValues(v);
    }
    inline bool writeWorldProposal(RakNet::BitStream& out, RakNet::RakNetGUID owner, const WorldProposal& v)
    {
        if (!validWorldProposal(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_WORLD_PROPOSAL)); out.Write(owner); out.Write(v.sequence);
        writeWorldValues(out, v.values); return true;
    }
    inline bool readWorldProposal(RakNet::BitStream& in, WorldProposal& result)
    {
        WorldProposal v;
        if (!in.Read(v.sequence) || !v.sequence || !readWorldValues(in, v.values) || in.GetNumberOfUnreadBits()) return false;
        result = v; return true;
    }
    inline bool writeSharedWorld(RakNet::BitStream& out, RakNet::RakNetGUID server, const SharedWorld& v)
    {
        if (!validSharedWorld(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_WORLD_STATE)); out.Write(server); out.Write(v.revision); out.Write(v.owner);
        writeWorldValues(out, v.values); return true;
    }
    inline bool readSharedWorld(RakNet::BitStream& in, SharedWorld& result)
    {
        SharedWorld v;
        if (!in.Read(v.revision) || !v.revision || !in.Read(v.owner)
            || !readWorldValues(in, v.values) || in.GetNumberOfUnreadBits()) return false;
        result = v; return true;
    }
}
