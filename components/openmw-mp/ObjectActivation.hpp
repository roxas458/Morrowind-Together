#pragma once
#include <components/openmw-mp/ObjectBinding.hpp>
#include <map>
#include <tuple>

namespace mwmp
{
    // An observed activation attempt, not a command to execute a script.
    inline constexpr std::size_t maxActivationRecords = 4096;
    inline unsigned activationAdvance(std::uint32_t previous, std::uint32_t next)
    { return next > previous ? next - previous : 0; }

    class ActivationObservations
    {
        using Key = std::tuple<RemotePlayerId, PlayerCell, ObjectKey, std::string>;
        std::map<Key, std::uint32_t> mSeen;
    public:
        void clear() { mSeen.clear(); }
        template<class Keep> void prune(Keep&& keep)
        {
            std::erase_if(mSeen, [&](const auto& entry) {
                return !keep(std::get<0>(entry.first), std::get<1>(entry.first));
            });
        }
        unsigned observe(RemotePlayerId owner, const PlayerCell& cell, const ObjectState& value)
        {
            if (value.kind != ObjectKind::Activator || value.contentFile < 0 || !validObjectState(cell, value))
                return 0;
            const Key key{owner, cell, objectKey(value), canonicalCellId(value.baseId)};
            auto it = mSeen.find(key);
            if (it == mSeen.end())
            {
                if (mSeen.size() < maxActivationRecords) mSeen.emplace(key, value.activationRevision);
                return 0; // late join baseline: never replay old interactions
            }
            const auto delta = activationAdvance(it->second, value.activationRevision);
            if (delta) it->second = value.activationRevision;
            return delta;
        }
    };
}
