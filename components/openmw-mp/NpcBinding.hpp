#pragma once
#include <components/openmw-mp/NpcSnapshot.hpp>
#include <components/openmw-mp/NpcStability.hpp>
#include <map>
#include <optional>

namespace mwmp
{
    struct NpcBindingSummary
    {
        unsigned matched = 0, missing = 0, mismatched = 0, ambiguous = 0;
        bool operator==(const NpcBindingSummary&) const = default;
    };

    enum class NpcBindingResult { Matched, Missing, Mismatched, Ambiguous };

    // The index owns only caller-supplied handles. Never retain it across cell unloads.
    template<class Handle>
    class NpcBindingIndex
    {
        using Key = std::pair<std::int32_t, std::uint32_t>;
        struct Entry
        {
            std::string base;
            Handle handle;
            bool ambiguous = false;
        };
        std::map<Key, Entry> mEntries;
    public:
        void add(std::int32_t contentFile, std::uint32_t reference, std::string_view base, Handle handle)
        {
            if (contentFile < 0 || !reference || base.empty()) return;
            auto [it, inserted] = mEntries.try_emplace(Key{contentFile, reference},
                Entry{canonicalCellId(base), std::move(handle), false});
            if (!inserted) it->second.ambiguous = true;
        }

        std::pair<NpcBindingResult, std::optional<Handle>> find(const NpcState& actor) const
        {
            const auto it = mEntries.find({actor.contentFile, actor.reference});
            if (it == mEntries.end()) return {NpcBindingResult::Missing, std::nullopt};
            if (it->second.ambiguous) return {NpcBindingResult::Ambiguous, std::nullopt};
            if (it->second.base != canonicalCellId(actor.baseId))
                return {NpcBindingResult::Mismatched, std::nullopt};
            return {NpcBindingResult::Matched, it->second.handle};
        }
    };

    // Identical resolver for the native adapter and engine-independent regression probe.
    template<class Handle, class Visitor>
    NpcBindingSummary bindNpcBatch(const PlayerCell& loadedCell, const NpcBatch& batch,
        const NpcBindingIndex<Handle>& index, Visitor&& visitor, const NpcCellClaims* claims = nullptr)
    {
        NpcBindingSummary summary;
        if (loadedCell.kind == CellKind::Unavailable || loadedCell != batch.cell) return summary;
        for (const auto& actor : batch.actors)
        {
            if (claims)
            {
                if (claims->ambiguous(actor)) { ++summary.ambiguous; continue; }
                if (actor.contentFile < 0) continue;
            }
            const auto [result, handle] = index.find(actor);
            switch (result)
            {
                case NpcBindingResult::Matched: ++summary.matched; visitor(*handle, actor); break;
                case NpcBindingResult::Missing: ++summary.missing; break;
                case NpcBindingResult::Mismatched: ++summary.mismatched; break;
                case NpcBindingResult::Ambiguous: ++summary.ambiguous; break;
            }
        }
        return summary;
    }
}
