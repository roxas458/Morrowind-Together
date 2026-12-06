#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace mwmp
{
    // Engine-facing state must not expose CrabNet or Windows headers.
    using RemotePlayerId = std::uint64_t;
    struct PlayerAppearance
    {
        std::string race, head, hair;
        bool male = true;
        std::array<std::string, 19> equipment{};
        bool operator==(const PlayerAppearance&) const = default;
    };
    struct PlayerSnapshot
    {
        std::uint32_t sequence = 0;
        std::string cell;
        std::array<float, 3> position{};
        std::array<float, 3> rotation{};
        PlayerAppearance appearance;
    };

}
