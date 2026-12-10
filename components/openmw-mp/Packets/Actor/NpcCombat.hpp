#pragma once
#include <components/openmw-mp/NpcCombat.hpp>
#include <BitStream.h>
#include <utility>
namespace mwmp
{
    inline void writeCombatId(RakNet::BitStream& out, const std::string& value)
    {
        out.Write(static_cast<std::uint16_t>(value.size()));
        for (unsigned char ch : value) out.Write(ch);
    }
    inline bool readCombatId(RakNet::BitStream& in, std::string& value)
    {
        std::uint16_t size{};
        if (!in.Read(size) || size > 128) return false;
        value.clear();
        value.reserve(size);
        for (unsigned i = 0; i < size; ++i)
        {
            unsigned char ch{};
            if (!in.Read(ch) || !ch) return false;
            value.push_back(static_cast<char>(ch));
        }
        return true;
    }
    inline void writeNpcCombat(RakNet::BitStream& out, const NpcCombat& value)
    {
        out.Write(static_cast<std::uint8_t>(value.engaged));
        writeCombatId(out, value.group);
        if (!value.group.empty())
        {
            writeCombatId(out, value.start); writeCombatId(out, value.stop);
            out.Write(value.phase); out.Write(value.speed);
        }
    }
    inline bool readNpcCombat(RakNet::BitStream& in, NpcCombat& result)
    {
        NpcCombat value;
        std::uint8_t engaged{};
        if (!in.Read(engaged) || engaged > 1 || !readCombatId(in, value.group)) return false;
        value.engaged = engaged != 0;
        if (!value.group.empty() && (!readCombatId(in, value.start) || !readCombatId(in, value.stop)
            || !in.Read(value.phase) || !in.Read(value.speed))) return false;
        if (!validNpcCombat(value)) return false;
        result = std::move(value);
        return true;
    }
}
