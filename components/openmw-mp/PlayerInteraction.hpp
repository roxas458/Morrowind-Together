#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace mwmp
{
    struct PlayerIdentity
    {
        std::uint16_t slot = 0;
        std::string name;
        bool operator==(const PlayerIdentity&) const = default;
    };
    struct PlayerChat
    {
        std::uint32_t sequence = 0;
        std::string text;
    };
    inline bool validPlayerName(std::string_view name)
    {
        if (name.empty() || name.size() > 32 || name.front() == ' ' || name.back() == ' ') return false;
        for (unsigned char ch : name)
            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
                || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '_' || ch == '-')) return false;
        return true;
    }
    inline std::string safePlayerName(std::string_view name, std::uint16_t slot)
    {
        return validPlayerName(name) ? std::string(name) : "Player " + std::to_string(slot);
    }
    // Strict bounded UTF-8. Reject control characters, bidi overrides and line separators.
    inline bool validChatText(std::string_view text)
    {
        if (text.empty() || text.size() > 256 || text.find_first_not_of(' ') == std::string_view::npos) return false;
        for (std::size_t i = 0; i < text.size();)
        {
            const auto lead = static_cast<unsigned char>(text[i++]);
            std::uint32_t cp = lead;
            unsigned extra = 0;
            if (lead >= 0xc2 && lead <= 0xdf) { cp = lead & 31; extra = 1; }
            else if (lead >= 0xe0 && lead <= 0xef) { cp = lead & 15; extra = 2; }
            else if (lead >= 0xf0 && lead <= 0xf4) { cp = lead & 7; extra = 3; }
            else if (lead >= 0x80) return false;
            if (i + extra > text.size()) return false;
            for (unsigned j = 0; j < extra; ++j)
            {
                const auto ch = static_cast<unsigned char>(text[i++]);
                if ((ch & 0xc0) != 0x80) return false;
                cp = (cp << 6) | (ch & 63);
            }
            if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800)
                || (extra == 3 && cp < 0x10000) || cp > 0x10ffff
                || (cp >= 0xd800 && cp <= 0xdfff) || cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)
                || (cp >= 0x2028 && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069)
                || cp == 0x200e || cp == 0x200f || cp == 0x061c) return false;
        }
        return true;
    }
}
