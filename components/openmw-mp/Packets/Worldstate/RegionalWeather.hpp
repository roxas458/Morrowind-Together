#pragma once
#include <components/openmw-mp/RegionalWeather.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_REGION_WEATHER_STATE <= 255);
    inline constexpr unsigned maxRegionWeatherPacketBytes = 512;
    inline bool writeRegionWeather(RakNet::BitStream& out, RakNet::RakNetGUID guid, const RegionWeatherProposal& v)
    {
        if (!validRegionWeather(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_REGION_WEATHER_PROPOSAL)); out.Write(guid);
        out.Write(v.sequence); writeCell(out, v.cell); writeAppearanceId(out, v.region); out.Write(v.target);
        return true;
    }
    inline bool readRegionWeather(RakNet::BitStream& in, RegionWeatherProposal& result)
    {
        RegionWeatherProposal v;
        if (!in.Read(v.sequence) || !readCell(in, v.cell) || !readAppearanceId(in, v.region)
            || !in.Read(v.target) || in.GetNumberOfUnreadBits() || !validRegionWeather(v)) return false;
        result = std::move(v); return true;
    }
    inline bool writeRegionWeather(RakNet::BitStream& out, RakNet::RakNetGUID guid, const RegionWeatherState& v)
    {
        if (!validRegionWeather(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_REGION_WEATHER_STATE)); out.Write(guid);
        out.Write(v.revision); out.Write(v.owner); writeAppearanceId(out, v.region); out.Write(v.target);
        return true;
    }
    inline bool readRegionWeather(RakNet::BitStream& in, RegionWeatherState& result)
    {
        RegionWeatherState v;
        if (!in.Read(v.revision) || !in.Read(v.owner) || !readAppearanceId(in, v.region)
            || !in.Read(v.target) || in.GetNumberOfUnreadBits() || !validRegionWeather(v)) return false;
        result = std::move(v); return true;
    }
}
