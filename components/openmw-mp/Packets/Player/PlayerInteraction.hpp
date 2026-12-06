#pragma once
#include <components/openmw-mp/PlayerInteraction.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <BitStream.h>
#include <RakNetTypes.h>
#include <utility>

namespace mwmp
{
    static_assert(ID_MT_PLAYER_CHAT <= 255);
    inline constexpr unsigned maxInteractionPacketBytes = 512;
    inline void writeInteractionText(RakNet::BitStream& out, std::string_view text)
    {
        out.Write(static_cast<std::uint16_t>(text.size()));
        for (unsigned char c : text) out.Write(c);
    }
    inline bool readInteractionText(RakNet::BitStream& in, std::string& result, unsigned cap)
    {
        std::uint16_t size{};
        if (!in.Read(size) || size == 0 || size > cap) return false;
        std::string next;
        next.reserve(size);
        for (unsigned i = 0; i < size; ++i)
        {
            unsigned char c{};
            if (!in.Read(c)) return false;
            next.push_back(static_cast<char>(c));
        }
        result = std::move(next);
        return true;
    }
    inline bool writePresence(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerIdentity& value)
    {
        if (!validPlayerName(value.name)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_PRESENCE));
        out.Write(guid);
        out.Write(value.slot);
        writeInteractionText(out, value.name);
        return true;
    }
    inline bool readPresence(RakNet::BitStream& in, PlayerIdentity& result)
    {
        PlayerIdentity next;
        if (!in.Read(next.slot) || !readInteractionText(in, next.name, 32)
            || in.GetNumberOfUnreadBits() != 0 || !validPlayerName(next.name)) return false;
        result = std::move(next);
        return true;
    }
    inline bool writeChat(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerChat& value)
    {
        if (!value.sequence || !validChatText(value.text)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_CHAT));
        out.Write(guid);
        out.Write(value.sequence);
        writeInteractionText(out, value.text);
        return true;
    }
    inline bool readChat(RakNet::BitStream& in, PlayerChat& result)
    {
        PlayerChat next;
        if (!in.Read(next.sequence) || !next.sequence || !readInteractionText(in, next.text, 256)
            || in.GetNumberOfUnreadBits() != 0 || !validChatText(next.text)) return false;
        result = std::move(next);
        return true;
    }
}
