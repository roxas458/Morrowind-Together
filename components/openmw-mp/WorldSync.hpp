#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <chrono>
#include <cmath>
#include <limits>

namespace mwmp
{
    // Observation only: this foundation does not change native globals or run world scripts.
    struct WorldValues
    {
        std::int32_t daysPassed = 0;
        float hour = 0.f;
        float timeScale = 0.f;
        std::int32_t weather = -1, nextWeather = -1;
        float weatherTransition = 0.f;
        bool operator==(const WorldValues&) const = default;
    };
    inline bool validWorldValues(const WorldValues& v)
    {
        return v.daysPassed >= 0 && v.daysPassed <= 10000000
            && std::isfinite(v.hour) && v.hour >= 0.f && v.hour < 24.f
            && std::isfinite(v.timeScale) && v.timeScale >= 0.f && v.timeScale <= 10000.f
            && v.weather >= -1 && v.weather <= 255 && v.nextWeather >= -1 && v.nextWeather <= 255
            && std::isfinite(v.weatherTransition) && v.weatherTransition >= 0.f && v.weatherTransition <= 1.f;
    }
    inline double worldHours(const WorldValues& v) { return static_cast<double>(v.daysPassed) * 24.0 + v.hour; }
    struct WorldProposal
    {
        std::uint32_t sequence = 0;
        WorldValues values;
    };
    struct SharedWorld
    {
        std::uint64_t revision = 0;
        RemotePlayerId owner = 0; // zero means frozen checkpoint, not a live publisher
        WorldValues values;
        bool operator==(const SharedWorld&) const = default;
    };
    inline bool validWorldProposal(const WorldProposal& v) { return v.sequence && validWorldValues(v.values); }
    inline bool validSharedWorld(const SharedWorld& v) { return v.revision && validWorldValues(v.values); }
    inline constexpr auto worldHeartbeat = std::chrono::seconds(2);
    inline constexpr auto worldTimeout = std::chrono::seconds(8);
    inline constexpr auto worldMinInterval = std::chrono::milliseconds(400);

    // In-memory checkpoint survives lease loss and reconnect during this server process.
    // Persistence to disk and native world application are separate later stages.
    struct WorldRegistry
    {
        SharedWorld checkpoint;
        std::uint32_t ownerSequence = 0;
        std::chrono::steady_clock::time_point received{};
        bool expire(std::chrono::steady_clock::time_point now)
        {
            if (!checkpoint.owner || now < received || now - received < worldTimeout) return false;
            return release(checkpoint.owner);
        }
        bool release(RemotePlayerId owner)
        {
            if (!owner || checkpoint.owner != owner) return false;
            checkpoint.owner = 0; ownerSequence = 0; received = {};
            if (checkpoint.revision != std::numeric_limits<std::uint64_t>::max()) ++checkpoint.revision;
            return true;
        }
        bool accept(RemotePlayerId owner, const WorldProposal& proposal, std::chrono::steady_clock::time_point now)
        {
            if (!owner || !validWorldProposal(proposal) || checkpoint.revision == std::numeric_limits<std::uint64_t>::max()) return false;
            if (checkpoint.owner && (checkpoint.owner != owner || proposal.sequence <= ownerSequence
                || now < received || now - received < worldMinInterval)) return false;
            if (checkpoint.revision && worldHours(proposal.values) < worldHours(checkpoint.values)) return false;
            const bool changed = checkpoint.owner != owner || checkpoint.values != proposal.values || !checkpoint.revision;
            checkpoint.owner = owner; checkpoint.values = proposal.values; ownerSequence = proposal.sequence; received = now;
            if (changed) ++checkpoint.revision;
            return true;
        }
    };
}
