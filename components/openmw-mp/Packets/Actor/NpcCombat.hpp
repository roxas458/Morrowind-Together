#pragma once
#include <components/openmw-mp/NpcCombat.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
namespace mwmp
{
    inline void writeNpcCombat(RakNet::BitStream& out, const NpcCombat& value)
    {
        out.Write(static_cast<std::uint8_t>(value.engaged));
        writeAppearanceId(out, value.group);
        if (!value.group.empty())
        {
            writeAppearanceId(out, value.start); writeAppearanceId(out, value.stop);
            out.Write(value.phase); out.Write(value.speed);
        }
    }
    inline bool readNpcCombat(RakNet::BitStream& in, NpcCombat& result)
    {
        NpcCombat value;
        std::uint8_t engaged{};
        if (!in.Read(engaged) || engaged > 1 || !readAppearanceId(in, value.group)) return false;
        value.engaged = engaged != 0;
        if (!value.group.empty() && (!readAppearanceId(in, value.start) || !readAppearanceId(in, value.stop)
            || !in.Read(value.phase) || !in.Read(value.speed))) return false;
        if (!validNpcCombat(value)) return false;
        result = std::move(value);
        return true;
    }
}
