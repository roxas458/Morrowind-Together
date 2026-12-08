#pragma once
#include <components/openmw-mp/ObjectSnapshot.hpp>

namespace mwmp
{
    // Use the local send time, NOT the echo receive time, to authorize native actions.
    // The server lease starts no earlier than the send time; leave a safety margin.
    inline constexpr auto objectLocalAuthorityTimeout = std::chrono::seconds(2);
    inline bool objectLocalGrantFresh(std::chrono::steady_clock::time_point sent,
        std::chrono::steady_clock::time_point now)
    {
        return now >= sent && now - sent < objectLocalAuthorityTimeout;
    }
    inline bool objectReleaseApplies(std::uint32_t cached, std::uint32_t released)
    { return cached != 0 && released >= cached; }
}
