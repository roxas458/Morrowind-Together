#pragma once
#include <components/openmw-mp/WorldSync.hpp>
#include <array>
#include <map>
#include <string_view>

namespace mwmp
{
    // Explicitly opt-in content records; never overwrite arbitrary native quest/player globals.
    inline constexpr std::array<std::pair<std::string_view, char>, 3> sharedGlobalSchema{{
        {"mt_shared_short", 's'}, {"mt_shared_long", 'l'}, {"mt_shared_float", 'f'}
    }};
    struct SharedGlobalValue
    {
        char type = ' ';
        double value = 0.0;
        bool operator==(const SharedGlobalValue&) const = default;
    };
    using SharedGlobals = std::map<std::string, SharedGlobalValue>;
    inline bool validSharedGlobal(std::string_view id, const SharedGlobalValue& v)
    {
        bool allowed = false;
        for (const auto& [name, type] : sharedGlobalSchema)
            if (id == name && v.type == type) allowed = true;
        if (!allowed || !std::isfinite(v.value)) return false;
        if (v.type == 'f') return std::abs(v.value) <= 1000000000.0
            && static_cast<double>(static_cast<float>(v.value)) == v.value;
        const double lower = v.type == 's' ? -32768.0 : -2147483648.0;
        const double upper = v.type == 's' ? 32767.0 : 2147483647.0;
        return v.value >= lower && v.value <= upper && std::trunc(v.value) == v.value;
    }
    inline bool validSharedGlobals(const SharedGlobals& values)
    {
        if (values.empty() || values.size() > sharedGlobalSchema.size()) return false;
        for (const auto& [id, value] : values) if (!validSharedGlobal(id, value)) return false;
        return true;
    }
    inline bool sameGlobalSchema(const SharedGlobals& a, const SharedGlobals& b)
    {
        if (a.size() != b.size()) return false;
        for (const auto& [id, v] : a)
        {
            const auto it = b.find(id);
            if (it == b.end() || it->second.type != v.type) return false;
        }
        return true;
    }
    struct GlobalProposal
    {
        std::uint32_t sequence = 0;
        std::uint64_t baseRevision = 0;
        SharedGlobals values;
    };
    struct GlobalCheckpoint
    {
        std::uint64_t revision = 0;
        RemotePlayerId owner = 0;
        SharedGlobals values;
        bool operator==(const GlobalCheckpoint&) const = default;
    };
    inline bool validGlobalProposal(const GlobalProposal& v)
    { return v.sequence && validSharedGlobals(v.values); }
    inline bool validGlobalCheckpoint(const GlobalCheckpoint& v)
    { return v.revision && validSharedGlobals(v.values); }

    struct GlobalRegistry
    {
        GlobalCheckpoint checkpoint;
        std::uint32_t sequence = 0;
        std::chrono::steady_clock::time_point received{};
        bool reconcileOwner(RemotePlayerId worldOwner)
        {
            if (!checkpoint.owner || checkpoint.owner == worldOwner) return false;
            checkpoint.owner = 0; sequence = 0; received = {};
            if (checkpoint.revision < std::numeric_limits<std::uint64_t>::max()) ++checkpoint.revision;
            return true;
        }
        bool accept(RemotePlayerId sender, RemotePlayerId worldOwner, const GlobalProposal& v,
            std::chrono::steady_clock::time_point now)
        {
            if (!sender || sender != worldOwner || !validGlobalProposal(v)
                || checkpoint.revision == std::numeric_limits<std::uint64_t>::max()
                || v.baseRevision != checkpoint.revision) return false;
            if (checkpoint.owner && (checkpoint.owner != sender || v.sequence <= sequence
                || now < received || now - received < worldMinInterval)) return false;
            if (checkpoint.revision && (!sameGlobalSchema(checkpoint.values, v.values)
                || (!checkpoint.owner && checkpoint.values != v.values))) return false;
            const bool changed = !checkpoint.revision || checkpoint.owner != sender || checkpoint.values != v.values;
            if (changed) checkpoint = {checkpoint.revision + 1, sender, v.values};
            sequence = v.sequence; received = now;
            return true;
        }
    };
}
