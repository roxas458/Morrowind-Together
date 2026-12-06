#pragma once
#include <components/openmw-mp/PlayerStatistics.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <BitStream.h>
#include <RakNetTypes.h>
#include <utility>

namespace mwmp
{
    static_assert(ID_MT_PLAYER_STATISTICS <= 255);
    inline constexpr unsigned maxStatisticsPacketBytes = 1024;
    inline void writeStatistic(RakNet::BitStream& out, const StatisticValue& value)
    {
        out.Write(static_cast<std::uint8_t>(value.present));
        out.Write(value.base); out.Write(value.modifier); out.Write(value.damage); out.Write(value.progress);
    }
    inline bool readStatistic(RakNet::BitStream& in, StatisticValue& value)
    {
        std::uint8_t present{};
        if (!in.Read(present) || present > 1 || !in.Read(value.base) || !in.Read(value.modifier)
            || !in.Read(value.damage) || !in.Read(value.progress)) return false;
        value.present = present != 0;
        return true;
    }
    inline bool writeStatistics(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerStatistics& state)
    {
        if (!validStatistics(state)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_STATISTICS));
        out.Write(guid);
        out.Write(state.revision);
        const auto& v = state.values;
        out.Write(v.level); out.Write(v.levelProgress); out.Write(static_cast<std::uint8_t>(v.dead));
        for (const auto& stat : v.dynamics)
        {
            out.Write(stat.base); out.Write(stat.modifier); out.Write(stat.current);
        }
        for (const auto& stat : v.attributes) writeStatistic(out, stat);
        for (const auto& stat : v.skills) writeStatistic(out, stat);
        return true;
    }
    inline bool readStatistics(RakNet::BitStream& in, PlayerStatistics& result)
    {
        PlayerStatistics next;
        auto& v = next.values;
        std::uint8_t dead{};
        if (!in.Read(next.revision) || !in.Read(v.level) || !in.Read(v.levelProgress)
            || !in.Read(dead) || dead > 1) return false;
        v.dead = dead != 0;
        for (auto& stat : v.dynamics)
            if (!in.Read(stat.base) || !in.Read(stat.modifier) || !in.Read(stat.current)) return false;
        for (auto& stat : v.attributes) if (!readStatistic(in, stat)) return false;
        for (auto& stat : v.skills) if (!readStatistic(in, stat)) return false;
        if (in.GetNumberOfUnreadBits() != 0 || !validStatistics(next)) return false;
        result = std::move(next);
        return true;
    }
}
