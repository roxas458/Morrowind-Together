#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/openmw-mp/NpcStatistics.hpp>
#include <components/openmw-mp/NpcCombat.hpp>
#include <vector>
#include <chrono>

namespace mwmp
{
    // ESM3 content reference or publisher-local generated reference (contentFile == -1).
    struct NpcState
    {
        std::int32_t contentFile = -1;
        std::uint32_t reference = 0;
        std::string baseId;
        std::array<float, 3> position{}, rotation{};
        MotionGroup motion = MotionGroup::Idle;
        float motionSpeed = 1.f;
        NpcStatistics statistics;
        NpcCombat combat;
        bool operator==(const NpcState&) const = default;
    };
    constexpr unsigned maxNpcStates = 32;
    inline constexpr auto npcAuthorityTimeout = std::chrono::seconds(2);
    inline bool npcLeaseFresh(std::chrono::steady_clock::time_point received,
        std::chrono::steady_clock::time_point now)
    {
        return now >= received && now - received < npcAuthorityTimeout;
    }
    struct NpcBatch
    {
        std::uint32_t sequence = 0;
        PlayerCell cell;
        std::vector<NpcState> actors;
        bool complete = false; // Absence is meaningful only in a complete snapshot.
    };
}
