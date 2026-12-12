#pragma once
#include <components/openmw-mp/ContainerTransfer.hpp>

namespace mwmp
{
    static_assert(ID_MT_CONTAINER_TRANSFER <= 255);
    inline constexpr unsigned maxTransferPacketBytes = 1024;

    inline bool writeTransfer(RakNet::BitStream& out, RakNet::RakNetGUID sender,
        TransferStatus status, const ContainerTransfer& t)
    {
        if (!validTransfer(t) || status > TransferStatus::Unknown) return false;
        out.Write(static_cast<unsigned char>(ID_MT_CONTAINER_TRANSFER));
        out.Write(sender);
        out.Write(static_cast<std::uint8_t>(status));
        out.Write(t.origin);
        out.Write(t.sequence);
        writeCell(out, t.cell);
        out.Write(t.key.first);
        out.Write(t.key.second);
        writeAppearanceId(out, t.base);
        out.Write(t.cellRevision);
        out.Write(t.inventoryRevision);
        out.Write(static_cast<std::uint8_t>(t.op));
        writeAppearanceId(out, t.item);
        out.Write(t.count);
        if (t.op == ContainerOp::GroundDrop) for (float v : t.dropPosition) out.Write(v);
        return out.GetNumberOfBytesUsed() <= maxTransferPacketBytes;
    }

    inline bool readTransfer(RakNet::BitStream& in, TransferStatus& status, ContainerTransfer& result)
    {
        ContainerTransfer t;
        std::uint8_t mode{}, op{};
        if (!in.Read(mode) || mode > static_cast<std::uint8_t>(TransferStatus::Unknown)
            || !in.Read(t.origin) || !in.Read(t.sequence) || !readCell(in, t.cell)
            || !in.Read(t.key.first) || !in.Read(t.key.second) || !readAppearanceId(in, t.base)
            || !in.Read(t.cellRevision) || !in.Read(t.inventoryRevision) || !in.Read(op)
            || !readAppearanceId(in, t.item) || !in.Read(t.count)) return false;
        t.op = static_cast<ContainerOp>(op);
        if (t.op == ContainerOp::GroundDrop) for (float& v : t.dropPosition) if (!in.Read(v)) return false;
        if (in.GetNumberOfUnreadBits() || !validTransfer(t)) return false;
        result = std::move(t);
        status = static_cast<TransferStatus>(mode);
        return true;
    }
}
