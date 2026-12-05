#include "BasePacket.hpp"
#include <components/esm3/loadcell.hpp>

bool mwmp::BasePacket::RWCell(ESM::Cell& cell, bool write)
{
    if (!packetValid || !bs)
        return packetValid = false;
    // Transfer fields, not the native DATAstruct or modern Cell internals.
    std::int32_t flags = write ? cell.mData.mFlags : 0;
    std::int32_t x = write ? cell.mData.mX : 0;
    std::int32_t y = write ? cell.mData.mY : 0;
    std::string name = write ? cell.mName : std::string{};
    if (!RW(flags, write) || !RW(x, write) || !RW(y, write) || !RW(name, write, true, 1024))
        return false;
    if (!write)
    {
        cell.mData.mFlags = flags;
        cell.mData.mX = x;
        cell.mData.mY = y;
        cell.mName = std::move(name);
        cell.updateId();
    }
    return true;
}
