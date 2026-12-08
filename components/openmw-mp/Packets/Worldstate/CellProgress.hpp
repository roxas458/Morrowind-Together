#pragma once
#include <components/openmw-mp/CellProgress.hpp>
#include <components/openmw-mp/Packets/Object/ObjectSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_CELL_PROGRESS <= 255);
    inline constexpr unsigned maxCellProgressPacketBytes = maxObjectPacketBytes + 512;

    inline bool writeCellProgress(RakNet::BitStream& out, RakNet::RakNetGUID server, const CellProgress& v)
    {
        if (!validCellProgress(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_CELL_PROGRESS)); out.Write(server);
        out.Write(v.revision); writeCell(out, v.cell); out.Write(v.visits);
        out.Write(static_cast<unsigned char>(v.archive.has_value()));
        if (v.archive && !writeObjectBatch(out, server, *v.archive, maxCellProgressPacketBytes)) return false;
        return out.GetNumberOfBytesUsed() <= maxCellProgressPacketBytes;
    }

    inline bool readCellProgress(RakNet::BitStream& in, RakNet::RakNetGUID server, CellProgress& result)
    {
        CellProgress v;
        unsigned char hasArchive{};
        if (!in.Read(v.revision) || !readCell(in, v.cell) || !in.Read(v.visits)
            || !in.Read(hasArchive) || hasArchive > 1) return false;
        if (hasArchive)
        {
            unsigned char type{}; RakNet::RakNetGUID guid;
            ObjectBatch batch;
            if (!in.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !in.Read(guid)
                || guid != server || !readObjectBatch(in, batch)) return false;
            v.archive = std::move(batch);
        }
        if (in.GetNumberOfUnreadBits() || !validCellProgress(v)) return false;
        result = std::move(v); return true;
    }
}
