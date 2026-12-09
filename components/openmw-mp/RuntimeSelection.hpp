#pragma once
#include <cstdint>
#include <set>
#include <utility>

namespace mwmp
{
    // Per-pass requested keys only. Never cache native handles across cell updates.
    class RequestedStaticRefs
    {
        using Key = std::pair<std::int32_t, std::uint32_t>;
        std::set<Key> mKeys;
    public:
        void add(std::int32_t file, std::uint32_t reference)
        {
            if (file >= 0 && reference) mKeys.emplace(file, reference);
        }
        bool contains(std::int32_t file, std::uint32_t reference) const
        {
            return mKeys.contains({file, reference});
        }
        bool empty() const { return mKeys.empty(); }
        template<class Range>
        explicit RequestedStaticRefs(const Range& states)
        {
            for (const auto& state : states) add(state.contentFile, state.reference);
        }
        RequestedStaticRefs() = default;
    };

    inline bool runtimeSelectionSelfTest()
    {
        RequestedStaticRefs refs;
        if (!refs.empty()) return false;
        refs.add(-1, 42);
        refs.add(0, 0);
        if (!refs.empty()) return false;
        refs.add(0, 42);
        refs.add(1, 42);
        refs.add(0, 42);
        return !refs.empty() && refs.contains(0, 42) && refs.contains(1, 42)
            && !refs.contains(-1, 42) && !refs.contains(2, 42)
            && !refs.contains(0, 43) && !refs.contains(0, 0);
    }
}
