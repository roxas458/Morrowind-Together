#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
#include <utility>

namespace mwmp
{
    static_assert(ID_MT_PLAYER_INVENTORY <= 255);
    inline constexpr unsigned maxInventoryPacketBytes = 18000;
    inline bool writeInventory(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerInventory& value)
    {
        if (!validInventory(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_INVENTORY));
        out.Write(guid);
        out.Write(value.revision);
        out.Write(static_cast<std::uint16_t>(value.items.size()));
        for (const auto& [id, count] : value.items)
        {
            writeAppearanceId(out, id);
            out.Write(count);
        }
        return true;
    }

    // Cursor follows the message ID and GUID. Failure never replaces the output.
    inline bool readInventory(RakNet::BitStream& in, PlayerInventory& result)
    {
        PlayerInventory next;
        std::uint16_t count{};
        if (!in.Read(next.revision) || !in.Read(count) || count > maxInventoryEntries) return false;
        for (unsigned i = 0; i < count; ++i)
        {
            std::string id;
            std::uint32_t amount{};
            if (!readAppearanceId(in, id) || !in.Read(amount) || !next.items.emplace(std::move(id), amount).second)
                return false;
        }
        if (in.GetNumberOfUnreadBits() != 0 || !validInventory(next)) return false;
        result = std::move(next);
        return true;
    }
}
