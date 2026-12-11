#pragma once
#include <components/openmw-mp/NpcSnapshot.hpp>
#include <map>

namespace mwmp
{
    inline constexpr auto npcHeartbeat = std::chrono::milliseconds(900);
    inline bool npcBatchDue(const NpcBatch& previous, const NpcBatch& next,
        std::chrono::steady_clock::time_point sent, std::chrono::steady_clock::time_point now)
    {
        return previous.cell != next.cell || previous.complete != next.complete || previous.actors != next.actors
            || now < sent || now - sent >= npcHeartbeat;
    }
    inline constexpr auto npcUnacknowledgedRetry = std::chrono::milliseconds(250);
    inline bool npcSuppressUnchanged(const NpcBatch& sentBatch, const NpcBatch& candidate,
        std::uint32_t acknowledgedSequence, std::chrono::steady_clock::time_point sent,
        std::chrono::steady_clock::time_point now)
    {
        if (npcBatchDue(sentBatch, candidate, sent, now)) return false;
        // A fresh earlier echo is not confirmation of the latest state. Retry
        // unchanged pending data more often than an acknowledged idle heartbeat.
        return acknowledgedSequence == sentBatch.sequence || now - sent < npcUnacknowledgedRetry;
    }
    using StaticNpcKey = std::pair<std::int32_t, std::uint32_t>;
    inline StaticNpcKey staticNpcKey(const NpcState& actor) { return {actor.contentFile, actor.reference}; }
    class NpcCellClaims
    {
        std::map<StaticNpcKey, unsigned> mClaims;
    public:
        void add(const NpcBatch& batch)
        {
            for (const auto& actor : batch.actors)
                if (actor.contentFile >= 0) ++mClaims[staticNpcKey(actor)];
        }
        bool ambiguous(const NpcState& actor) const
        {
            if (actor.contentFile < 0) return false;
            const auto it = mClaims.find(staticNpcKey(actor));
            return it != mClaims.end() && it->second > 1;
        }
    };
    template<class Map, class Times>
    unsigned expireNpcCache(Map& values, Times& times, std::chrono::steady_clock::time_point now)
    {
        unsigned removed = 0;
        for (auto it = values.begin(); it != values.end();)
        {
            const auto stamp = times.find(it->first);
            if (stamp == times.end() || !npcLeaseFresh(stamp->second, now))
            {
                if (stamp != times.end()) times.erase(stamp);
                it = values.erase(it);
                ++removed;
            }
            else ++it;
        }
        return removed;
    }
}
