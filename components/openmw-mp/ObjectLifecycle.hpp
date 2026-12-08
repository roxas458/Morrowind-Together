#pragma once
#include <components/openmw-mp/ObjectBinding.hpp>
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <map>
#include <set>

namespace mwmp
{
    using GeneratedObjectKey = std::pair<RemotePlayerId, std::uint32_t>;

    // References allocated at runtime are unique only within one publisher.
    class GeneratedObjectClaims
    {
        std::map<GeneratedObjectKey, std::set<PlayerCell>> mCells;
    public:
        void add(RemotePlayerId owner, const ObjectBatch& batch)
        {
            for (const auto& value : batch.objects)
                if (value.contentFile == -1 && validObjectState(batch.cell, value))
                    mCells[{owner, value.reference}].insert(batch.cell);
        }
        bool ambiguous(RemotePlayerId owner, std::uint32_t reference) const
        {
            const auto it = mCells.find({owner, reference});
            return it != mCells.end() && it->second.size() > 1;
        }
    };

    // Do not infer despawn from a partial/truncated batch.
    inline bool generatedObjectGone(const ObjectBatch& batch, std::uint32_t reference,
        ObjectKind kind, std::string_view base)
    {
        const auto it = std::find_if(batch.objects.begin(), batch.objects.end(), [&](const auto& value) {
            return value.contentFile == -1 && value.reference == reference;
        });
        if (it == batch.objects.end()) return batch.complete;
        return it->kind != kind || canonicalCellId(it->baseId) != canonicalCellId(base);
    }
}
