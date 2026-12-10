#pragma once
#include <cstdint>

namespace mwmp
{
    // Until native remote actors are enabled in gameplay, only an owner's
    // observed local-player target is supported. This is metadata, never a command.
    inline constexpr bool observedNpcTargetAllowed(std::uint64_t owner, std::uint64_t target,
        bool fresh, bool inScope, bool dead)
    {
        return owner != 0 && target == owner && fresh && inScope && !dead;
    }

    inline constexpr bool npcTargetPolicySelfTest()
    {
        return observedNpcTargetAllowed(10, 10, true, true, false)
            && !observedNpcTargetAllowed(10, 11, true, true, false)
            && !observedNpcTargetAllowed(0, 0, true, true, false)
            && !observedNpcTargetAllowed(10, 0, true, true, false)
            && !observedNpcTargetAllowed(10, 10, false, true, false)
            && !observedNpcTargetAllowed(10, 10, true, false, false)
            && !observedNpcTargetAllowed(10, 10, true, true, true);
    }
}
