#pragma once
#include <components/openmw-mp/NpcStatistics.hpp>
#include <components/openmw-mp/Packets/Player/PlayerStatistics.hpp>
namespace mwmp
{
    inline void writeNpcStatistics(RakNet::BitStream& out, const NpcStatistics& value)
    {
        out.Write(static_cast<std::uint8_t>(value.present));
        if (!value.present) return;
        out.Write(value.level);
        out.Write(static_cast<std::uint8_t>(value.dead));
        for (const auto& stat : value.dynamics)
        {
            out.Write(stat.base); out.Write(stat.modifier); out.Write(stat.current);
        }
        for (const auto& attr : value.attributes) writeStatistic(out, attr);
    }
    inline bool readNpcStatistics(RakNet::BitStream& in, NpcStatistics& result)
    {
        NpcStatistics value;
        std::uint8_t present{}, dead{};
        if (!in.Read(present) || present > 1) return false;
        value.present = present != 0;
        if (value.present)
        {
            if (!in.Read(value.level) || !in.Read(dead) || dead > 1) return false;
            value.dead = dead != 0;
            for (auto& stat : value.dynamics)
                if (!in.Read(stat.base) || !in.Read(stat.modifier) || !in.Read(stat.current)) return false;
            for (auto& attr : value.attributes) if (!readStatistic(in, attr)) return false;
        }
        if (!validNpcStatistics(value)) return false;
        result = value;
        return true;
    }
}
