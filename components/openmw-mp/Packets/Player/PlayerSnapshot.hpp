#pragma once
#include <components/openmw-mp/NetworkMessages.hpp>
#include <BitStream.h>
#include <RakNetTypes.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace mwmp
{
    // Transitional player-state protocol. Deliberately separate from the
    // old ID_PLAYER_POSITION processor until its engine hooks are migrated.
    static_assert(ID_MT_PLAYER_LEAVE <= 255);
    struct PlayerSnapshot
    {
        std::uint32_t sequence = 0;
        std::string cell;
        std::array<float, 3> position{};
        std::array<float, 3> rotation{};
    };

    inline bool validSnapshot(const PlayerSnapshot& value)
    {
        if (!value.sequence || value.cell.empty() || value.cell.size() > 256
            || value.cell.find('\0') != std::string::npos) return false;
        for (float f : value.position)
            if (!std::isfinite(f) || std::abs(f) > 1e8f) return false;
        for (float f : value.rotation)
            if (!std::isfinite(f) || std::abs(f) > 1000.f) return false;
        return true;
    }

    inline bool writeSnapshot(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerSnapshot& value)
    {
        if (!validSnapshot(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_SNAPSHOT));
        out.Write(guid);
        out.Write(value.sequence);
        out.Write(static_cast<std::uint16_t>(value.cell.size()));
        for (unsigned char c : value.cell) out.Write(c);
        for (float f : value.position) out.Write(f);
        for (float f : value.rotation) out.Write(f);
        return true;
    }

    inline bool readSnapshot(RakNet::BitStream& in, PlayerSnapshot& result)
    {
        PlayerSnapshot value;
        std::uint16_t length = 0;
        if (!in.Read(value.sequence) || !in.Read(length) || length == 0 || length > 256) return false;
        value.cell.reserve(length);
        for (unsigned i = 0; i < length; ++i)
        {
            unsigned char c{};
            if (!in.Read(c)) return false;
            value.cell.push_back(static_cast<char>(c));
        }
        for (float& f : value.position) if (!in.Read(f)) return false;
        for (float& f : value.rotation) if (!in.Read(f)) return false;
        if (in.GetNumberOfUnreadBits() != 0 || !validSnapshot(value)) return false;
        result = std::move(value);
        return true;
    }
}
