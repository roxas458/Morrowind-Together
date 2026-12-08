#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <components/openmw-mp/WorldSync.hpp>
#include <map>

namespace mwmp
{
    inline constexpr unsigned maxWeatherRegions = 128;
    inline constexpr auto regionWeatherHeartbeat = std::chrono::seconds(2);
    inline constexpr auto regionWeatherTimeout = std::chrono::seconds(8);
    struct RegionWeatherProposal
    {
        std::uint32_t sequence = 0;
        PlayerCell cell;
        std::string region;
        std::int32_t target = -1;
    };
    struct RegionWeatherState
    {
        std::uint64_t revision = 0;
        RemotePlayerId owner = 0;
        std::string region;
        std::int32_t target = -1;
        bool operator==(const RegionWeatherState&) const = default;
    };
    using RegionalWeather = std::map<std::string, RegionWeatherState>;
    inline bool validRegionWeatherTarget(std::int32_t target) { return target >= 0 && target <= 9; }
    inline bool validRegionWeather(const RegionWeatherProposal& value)
    { return value.sequence && validCell(value.cell) && value.cell.kind == CellKind::Exterior
        && validJournalId(value.region) && validRegionWeatherTarget(value.target); }
    inline bool validRegionWeather(const RegionWeatherState& value)
    { return value.revision && validJournalId(value.region) && validRegionWeatherTarget(value.target); }

    struct RegionalWeatherRegistry
    {
        struct Lease
        {
            std::uint32_t sequence = 0;
            PlayerCell cell;
            std::chrono::steady_clock::time_point received{};
        };
        RegionalWeather states;
        std::map<std::string, Lease> leases;
        bool release(const std::string& id)
        {
            auto it = states.find(id);
            if (it == states.end() || !it->second.owner) return false;
            it->second.owner = 0; ++it->second.revision; leases.erase(id);
            return true;
        }
        template<class Notify> void releaseOwner(RemotePlayerId owner, const PlayerCell& cell, Notify notify)
        {
            for (auto& [id, state] : states)
                if (state.owner == owner && (cell.kind != CellKind::Exterior || leases.at(id).cell.id != cell.id))
                    if (release(id)) notify(state);
        }
        template<class Notify> void expire(std::chrono::steady_clock::time_point now, Notify notify)
        {
            for (auto& [id, state] : states)
                if (state.owner && now >= leases.at(id).received && now - leases.at(id).received >= regionWeatherTimeout)
                    if (release(id)) notify(state);
        }
        template<class Notify> bool accept(RemotePlayerId owner, const RegionWeatherProposal& v,
            const PlayerCell& publishedCell, std::chrono::steady_clock::time_point now, Notify notify)
        {
            if (!owner || !validRegionWeather(v) || v.cell != publishedCell) return false;
            auto it = states.find(v.region);
            if (it == states.end() && states.size() >= maxWeatherRegions) return false;
            if (it != states.end())
            {
                const auto& state = it->second;
                if (state.owner && state.owner != owner) return false;
                if (state.owner)
                {
                    const auto& lease = leases.at(v.region);
                    if (v.sequence <= lease.sequence || now < lease.received
                        || now - lease.received < worldMinInterval) return false;
                }
                // A new publisher starts from the retained target, not a random local roll.
                if (!state.owner && v.target != state.target) return false;
            }
            for (auto& [id, state] : states)
                if (id != v.region && state.owner == owner && release(id)) notify(state);
            auto& state = states[v.region];
            const bool changed = !state.revision || state.owner != owner || state.target != v.target;
            if (changed) state = {state.revision + 1, owner, v.region, v.target};
            leases.insert_or_assign(v.region, Lease{v.sequence, v.cell, now});
            if (changed) notify(state);
            return true;
        }
    };
}
