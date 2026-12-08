#pragma once
#include <components/openmw-mp/Packets/Object/ObjectSnapshot.hpp>
#include <components/openmw-mp/ObjectAuthority.hpp>

namespace mwmp
{
    static_assert(ID_MT_OBJECT_RELEASE <= 255);
    inline bool writeObjectRelease(RakNet::BitStream& out, RakNet::RakNetGUID owner,
        const PlayerCell& cell, std::uint32_t sequence)
    {
        if (!sequence || !validCell(cell) || cell.kind == CellKind::Unavailable) return false;
        out.Write(static_cast<unsigned char>(ID_MT_OBJECT_RELEASE));
        out.Write(owner); writeCell(out, cell); out.Write(sequence);
        return true;
    }
    inline bool readObjectRelease(RakNet::BitStream& in, PlayerCell& cell, std::uint32_t& sequence)
    {
        return readCell(in, cell) && validCell(cell) && cell.kind != CellKind::Unavailable
            && in.Read(sequence) && sequence && in.GetNumberOfUnreadBits() == 0;
    }
}
