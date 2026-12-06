#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace mwmp
{
    // Engine-facing state must not expose CrabNet or Windows headers.
    using RemotePlayerId = std::uint64_t;
    struct PlayerSnapshot
    {
        std::uint32_t sequence = 0;
        std::string cell;
        std::array<float, 3> position{};
        std::array<float, 3> rotation{};
    };

}
