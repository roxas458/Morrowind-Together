#pragma once
#include <components/openmw-mp/ObjectBinding.hpp>

namespace mwmp
{
    // Absence is never evidence of deletion in a truncated snapshot.
    inline bool groundReplicaGone(const ObjectBatch& batch, std::uint32_t reference, std::string_view base)
    {
        const auto it = std::find_if(batch.objects.begin(), batch.objects.end(), [&](const auto& value) {
            return value.contentFile == -1 && value.reference == reference;
        });
        if (it == batch.objects.end()) return batch.complete;
        return it->kind != ObjectKind::GroundItem || canonicalCellId(it->baseId) != canonicalCellId(base);
    }
    class GroundItemClaims
    {
        std::map<std::pair<RemotePlayerId, std::uint32_t>, unsigned> mClaims;
    public:
        void add(RemotePlayerId owner, const ObjectBatch& batch)
        {
            for (const auto& value : batch.objects)
                if (value.contentFile == -1 && value.kind == ObjectKind::GroundItem)
                    ++mClaims[{owner, value.reference}];
        }
        bool ambiguous(RemotePlayerId owner, std::uint32_t reference) const
        {
            const auto it = mClaims.find({owner, reference});
            return it != mClaims.end() && it->second > 1;
        }
    };
    inline bool staticGroundCountAllowed(const ObjectState& local, const ObjectState& target)
    {
        return local.kind == ObjectKind::GroundItem && target.kind == ObjectKind::GroundItem
            && local.contentFile >= 0 && objectKey(local) == objectKey(target)
            && canonicalCellId(local.baseId) == canonicalCellId(target.baseId)
            && target.count <= local.count && local.enabled && target.enabled;
    }
}
