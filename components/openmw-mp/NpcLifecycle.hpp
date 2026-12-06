#pragma once
#include <components/openmw-mp/NpcSnapshot.hpp>
namespace mwmp
{
    inline const NpcState* findGeneratedNpc(const NpcBatch& batch, std::uint32_t reference)
    {
        if (batch.cell.kind != CellKind::Interior) return nullptr;
        for (const auto& actor : batch.actors)
            if (actor.contentFile == -1 && actor.reference == reference) return &actor;
        return nullptr;
    }
    inline bool removeGeneratedReplica(const NpcBatch& batch, std::uint32_t reference, std::string_view base)
    {
        const auto* actor = findGeneratedNpc(batch, reference);
        return actor ? canonicalCellId(actor->baseId) != canonicalCellId(base) : batch.complete;
    }
}
