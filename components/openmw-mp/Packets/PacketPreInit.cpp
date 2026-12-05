#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include "PacketPreInit.hpp"

mwmp::PacketPreInit::PacketPreInit(RakNet::RakPeerInterface *peer) : BasePacket(peer)
{
    packetID = ID_GAME_PREINIT;
}

void mwmp::PacketPreInit::Packet(RakNet::BitStream *newBitstream, bool send)
{
    BasePacket::Packet(newBitstream, send);
    if (!packetValid || !checksums) { packetValid = false; return; }

    // The stream may begin at the payload (server) or have its header consumed
    // (client). Validate actual reads, not an estimated total packet byte count.
    uint32_t count = send ? static_cast<uint32_t>(checksums->size()) : 0;
    if (!RW(count, send) || count > maxPlugins) { packetValid = false; return; }
    struct NAS { uint32_t hashN; uint32_t strSize; };
    std::vector<NAS> sizes(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        if (send)
        {
            const auto& entry = checksums->at(i);
            if (entry.first.empty() || entry.first.size() > pluginNameMaxLength || entry.second.size() > maxHashes)
            { packetValid = false; return; }
            sizes[i] = {static_cast<uint32_t>(entry.second.size()), static_cast<uint32_t>(entry.first.size())};
        }
        if (!RW(sizes[i], send) || sizes[i].strSize == 0
            || sizes[i].strSize > pluginNameMaxLength || sizes[i].hashN > maxHashes)
        { packetValid = false; return; }
    }
    PluginContainer decoded;
    if (!send) decoded.resize(count);
    auto& entries = send ? *checksums : decoded;
    for (uint32_t i = 0; i < count; ++i)
    {
        auto& entry = entries[i];
        if (!RW(entry.first, send, false, pluginNameMaxLength) || entry.first.size() != sizes[i].strSize)
        { packetValid = false; return; }
        if (!send) entry.second.resize(sizes[i].hashN);
        for (auto& hash : entry.second)
            if (!RW(hash, send)) return;
    }
    if (!send) *checksums = std::move(decoded);
}

void mwmp::PacketPreInit::setChecksums(mwmp::PacketPreInit::PluginContainer *newChecksums)
{
    checksums = newChecksums;
}
