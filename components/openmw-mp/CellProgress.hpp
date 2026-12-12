#pragma once
#include <components/openmw-mp/ObjectBinding.hpp>
#include <components/openmw-mp/Packets/Object/ObjectSnapshot.hpp>
#include <limits>

namespace mwmp
{
    // Bounded server-process memory. This is historical state, never a live object lease.
    inline constexpr unsigned maxProgressCells = 256;
    struct CellProgress
    {
        std::uint64_t revision = 0;
        PlayerCell cell;
        std::uint32_t visits = 0;
        std::optional<ObjectBatch> archive;
    };
    using CellProgressMap = std::map<PlayerCell, CellProgress>;

    inline bool validCellProgress(const CellProgress& v)
    {
        if (!v.revision || !validCell(v.cell) || v.cell.kind == CellKind::Unavailable
            || (!v.visits && !v.archive)) return false;
        if (!v.archive) return true;
        const auto& batch = *v.archive;
        if (batch.sequence != 1 || batch.cell != v.cell || batch.interaction != WorldInteraction::None
            || !validObjectBatch(batch)) return false;
        return std::all_of(batch.objects.begin(), batch.objects.end(), [](const auto& object) {
            return (object.contentFile >= 0 || object.contentFile == sharedDropFile) && !object.activationRevision;
        });
    }

    struct CellProgressRegistry
    {
        CellProgressMap cells;

        CellProgress* findOrCreate(const PlayerCell& cell)
        {
            if (!validCell(cell) || cell.kind == CellKind::Unavailable) return nullptr;
            auto it = cells.find(cell);
            if (it != cells.end()) return &it->second;
            if (cells.size() >= maxProgressCells) return nullptr;
            return &cells.emplace(cell, CellProgress{0, cell, 0, std::nullopt}).first->second;
        }

        const CellProgress* visit(const PlayerCell& cell)
        {
            auto* entry = findOrCreate(cell);
            if (!entry || entry->revision == std::numeric_limits<std::uint64_t>::max()
                || entry->visits == std::numeric_limits<std::uint32_t>::max()) return nullptr;
            ++entry->visits;
            ++entry->revision;
            return entry;
        }

        const CellProgress* observe(const ObjectBatch& batch)
        {
            if (batch.interaction != WorldInteraction::None || !validObjectBatch(batch)) return nullptr;
            // Do not persist owner-scoped generated IDs or replayable activation counters.
            std::map<ObjectKey, ObjectState> observed;
            for (auto object : batch.objects)
            {
                if (object.contentFile < 0) continue;
                object.activationRevision = 0;
                observed.emplace(objectKey(object), std::move(object));
            }
            if (!batch.complete && observed.empty()) return nullptr;
            auto old = cells.find(batch.cell);
            bool complete = batch.complete;
            if (old != cells.end() && old->second.archive)
            {
                // Incomplete observations do not imply absence. Keep the last known
                // records for missing static IDs, including explicit count-zero tombstones.
                for (const auto& value : old->second.archive->objects)
                {
                    if (value.contentFile == sharedDropFile)
                    {
                        // Server-owned drops are not part of an owner observation.
                        observed.emplace(objectKey(value), value);
                        continue;
                    }
                    const auto it = observed.find(objectKey(value));
                    if (it != observed.end() && (canonicalCellId(it->second.baseId) != canonicalCellId(value.baseId)
                        || it->second.kind != value.kind)) return nullptr;
                    if (it == observed.end() && (!batch.complete
                        || (value.kind == ObjectKind::GroundItem && value.count == 0)
                        || (value.kind == ObjectKind::Container && (value.container.present || value.door.present))))
                    {
                        // Retain explicit pickups and known container contents even if
                        // a later capture omits them. Such a merged archive is not complete.
                        observed.emplace(objectKey(value), value);
                        complete = false;
                    }
                    else if (it != observed.end() && value.kind == ObjectKind::Container
                        && value.container.present && !it->second.container.present)
                    {
                        // Missing payload (unresolved store or packet budget) is not an empty inventory.
                        it->second.container = value.container;
                        complete = false;
                    }
                    if (it != observed.end() && (value.kind == ObjectKind::Container || value.kind == ObjectKind::Door)
                        && value.door.present && !it->second.door.present)
                    {
                        it->second.door = value.door;
                        complete = false;
                    }
                    if (it != observed.end() && value.door.trapKnown && it->second.door.present
                        && !it->second.door.trapKnown)
                    {
                        it->second.door.trapKnown = true;
                        it->second.door.trapArmed = value.door.trapArmed;
                        complete = false;
                    }
                }
            }
            if (observed.size() > maxArchiveObjectStates || (!batch.complete && observed.empty())) return nullptr;
            ObjectBatch archive{1, batch.cell, {}, complete};
            for (auto& [key, object] : observed) archive.objects.push_back(std::move(object));
            if (!validObjectBatch(archive)) return nullptr;
            if (old != cells.end() && old->second.archive)
            {
                const auto& previous = *old->second.archive;
                if (previous.complete == archive.complete && previous.objects.size() == archive.objects.size()
                    && std::equal(previous.objects.begin(), previous.objects.end(), archive.objects.begin(), sameObjectState)) return nullptr;
            }
            // A merge must remain encodable; never commit an archive that cannot be replayed or saved.
            RakNet::BitStream encoded;
            if (!writeObjectBatch(encoded, RakNet::RakNetGUID{}, archive)) return nullptr;
            auto* entry = findOrCreate(batch.cell);
            if (!entry || entry->revision == std::numeric_limits<std::uint64_t>::max()) return nullptr;
            entry->archive = std::move(archive);
            ++entry->revision;
            return entry;
        }
    };
}
