#pragma once
#include <cstdint>
#include <map>
#include <optional>

namespace mwmp
{
    // Session-local native handles must never be used as network player IDs.
    // The generation prevents stale references after a reconnect.
    template<class Handle>
    class RemoteActorDirectory
    {
        std::uint64_t mGeneration = 0;
        std::map<std::uint64_t, Handle> mActors;
    public:
        bool reset(std::uint64_t generation)
        {
            if (generation == mGeneration) return false;
            mActors.clear();
            mGeneration = generation;
            return true;
        }
        bool bind(std::uint64_t generation, std::uint64_t player, const Handle& handle)
        {
            if (!generation || generation != mGeneration || !player) return false;
            for (const auto& [other, value] : mActors)
                if (other != player && value == handle) return false;
            mActors.insert_or_assign(player, handle);
            return true;
        }
        std::optional<Handle> resolve(std::uint64_t generation, std::uint64_t player) const
        {
            if (generation != mGeneration) return {};
            const auto found = mActors.find(player);
            return found == mActors.end() ? std::nullopt : std::optional<Handle>(found->second);
        }
        std::optional<std::uint64_t> playerFor(std::uint64_t generation, const Handle& handle) const
        {
            if (generation != mGeneration) return {};
            for (const auto& [id, value] : mActors)
                if (value == handle) return id;
            return {};
        }
        void erase(std::uint64_t player) { mActors.erase(player); }
        void clear() { mActors.clear(); }
    };

    inline bool remoteActorDirectorySelfTest()
    {
        RemoteActorDirectory<unsigned> directory;
        if (directory.bind(1, 10, 100) || !directory.reset(1)) return false;
        if (!directory.bind(1, 10, 100) || directory.bind(1, 11, 100)) return false;
        if (!directory.bind(1, 11, 101) || directory.resolve(1, 10) != 100
            || directory.playerFor(1, 101) != 11 || directory.resolve(2, 10)) return false;
        if (!directory.bind(1, 10, 102) || directory.playerFor(1, 100)) return false;
        directory.erase(11);
        if (directory.resolve(1, 11) || !directory.reset(2) || directory.resolve(2, 10)) return false;
        if (directory.bind(1, 10, 103) || !directory.bind(2, 10, 104)) return false;
        directory.clear();
        return !directory.resolve(2, 10) && !directory.playerFor(2, 104);
    }
}
