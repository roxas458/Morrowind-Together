#pragma once
#include <components/openmw-mp/ObjectSnapshot.hpp>
#include <map>
#include <optional>

namespace mwmp
{
    using ObjectKey = std::pair<std::int32_t, std::uint32_t>;
    inline ObjectKey objectKey(const ObjectState& value) { return {value.contentFile, value.reference}; }

    struct ObjectBindingSummary
    {
        unsigned matched = 0, missing = 0, mismatched = 0, ambiguous = 0, different = 0;
        bool operator==(const ObjectBindingSummary&) const = default;
        void merge(const ObjectBindingSummary& other)
        {
            matched += other.matched; missing += other.missing; mismatched += other.mismatched;
            ambiguous += other.ambiguous; different += other.different;
        }
    };
    enum class ObjectBindingResult { Matched, Missing, Mismatched, Ambiguous };

    // Handle lifetime is limited to the caller's loaded-cell operation.
    template<class Handle>
    class ObjectBindingIndex
    {
        struct Entry { std::string base; ObjectKind kind; Handle handle; bool ambiguous = false; };
        std::map<ObjectKey, Entry> mEntries;
    public:
        void add(std::int32_t file, std::uint32_t ref, std::string_view base, ObjectKind kind, Handle handle)
        {
            if (file < 0 || !ref || base.empty()) return;
            auto [it, inserted] = mEntries.try_emplace(ObjectKey{file, ref},
                Entry{canonicalCellId(base), kind, std::move(handle), false});
            if (!inserted) it->second.ambiguous = true;
        }
        std::pair<ObjectBindingResult, std::optional<Handle>> find(const ObjectState& value) const
        {
            const auto it = mEntries.find(objectKey(value));
            if (it == mEntries.end()) return {ObjectBindingResult::Missing, std::nullopt};
            if (it->second.ambiguous) return {ObjectBindingResult::Ambiguous, std::nullopt};
            if (it->second.base != canonicalCellId(value.baseId) || it->second.kind != value.kind)
                return {ObjectBindingResult::Mismatched, std::nullopt};
            return {ObjectBindingResult::Matched, it->second.handle};
        }
    };

    class ObjectCellClaims
    {
        std::map<ObjectKey, unsigned> mClaims;
    public:
        void add(const ObjectBatch& batch)
        {
            for (const auto& value : batch.objects)
                if (value.contentFile >= 0) ++mClaims[objectKey(value)];
        }
        bool ambiguous(const ObjectState& value) const
        {
            const auto it = mClaims.find(objectKey(value));
            return it != mClaims.end() && it->second > 1;
        }
    };

    inline bool sameObjectState(const ObjectState& a, const ObjectState& b)
    {
        if (objectKey(a) != objectKey(b) || canonicalCellId(a.baseId) != canonicalCellId(b.baseId)
            || a.kind != b.kind || a.enabled != b.enabled || a.count != b.count
            || a.container != b.container
            || a.door.present != b.door.present || a.door.teleport != b.door.teleport
            || a.door.locked != b.door.locked || a.door.lockLevel != b.door.lockLevel
            || a.door.trapKnown != b.door.trapKnown || a.door.trapArmed != b.door.trapArmed
            || a.door.motion != b.door.motion || std::abs(a.door.angle - b.door.angle) > 0.005f
            || !std::isfinite(a.scale) || !std::isfinite(b.scale) || std::abs(a.scale - b.scale) > 0.001f)
            return false;
        for (unsigned i = 0; i < 3; ++i)
            if (!std::isfinite(a.position[i]) || !std::isfinite(b.position[i])
                || !std::isfinite(a.rotation[i]) || !std::isfinite(b.rotation[i])
                || std::abs(a.position[i] - b.position[i]) > 0.5f
                || std::abs(npcAngleDelta(a.rotation[i], b.rotation[i])) > 0.005f) return false;
        return true;
    }

    // Visitor returns true if the local state differs; it must never retain handles.
    template<class Handle, class Visitor>
    ObjectBindingSummary bindObjectBatch(const PlayerCell& loadedCell, const ObjectBatch& batch,
        const ObjectBindingIndex<Handle>& index, const ObjectCellClaims& claims, Visitor&& visitor)
    {
        ObjectBindingSummary summary;
        if (loadedCell.kind == CellKind::Unavailable || loadedCell != batch.cell || !validObjectBatch(batch))
            return summary;
        for (const auto& value : batch.objects)
        {
            if (value.contentFile < 0) continue; // owner-scoped generated items have a separate resolver
            if (claims.ambiguous(value)) { ++summary.ambiguous; continue; }
            const auto [result, handle] = index.find(value);
            switch (result)
            {
                case ObjectBindingResult::Matched:
                    ++summary.matched;
                    if (visitor(*handle, value)) ++summary.different;
                    break;
                case ObjectBindingResult::Missing: ++summary.missing; break;
                case ObjectBindingResult::Mismatched: ++summary.mismatched; break;
                case ObjectBindingResult::Ambiguous: ++summary.ambiguous; break;
            }
        }
        return summary;
    }
}
