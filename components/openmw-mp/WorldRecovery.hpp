#pragma once
#include <components/openmw-mp/CellProgress.hpp>
#include <components/openmw-mp/RegionalWeather.hpp>
#include <components/openmw-mp/WorldTimeSync.hpp>

namespace mwmp
{
    // A replay fence describes the state sent before the first live update.
    struct WorldReplay
    {
        bool recovered = false;
        std::uint64_t worldRevision = 0, globalRevision = 0;
        std::uint16_t regions = 0, cells = 0;
        std::uint64_t questRevision = 0;
        bool operator==(const WorldReplay&) const = default;
    };
    inline bool validWorldReplay(const WorldReplay& v)
    {
        return v.questRevision != 0 && v.regions <= maxWeatherRegions && v.cells <= maxProgressCells;
    }
    inline bool worldReplayMatches(const WorldReplay& v, std::uint64_t worldRevision,
        std::uint64_t globalRevision, std::size_t regions, std::size_t cells, std::uint64_t questRevision)
    {
        return validWorldReplay(v) && v.worldRevision == worldRevision && v.globalRevision == globalRevision
            && v.regions == regions && v.cells == cells && v.questRevision == questRevision;
    }
    inline constexpr auto authorityPresenceTimeout = std::chrono::seconds(15);
    inline bool authorityPresenceFresh(const PlayerCell& cell, std::chrono::steady_clock::time_point stamp,
        std::chrono::steady_clock::time_point now)
    {
        return cell.kind != CellKind::Unavailable && validCell(cell)
            && stamp != std::chrono::steady_clock::time_point{} && now >= stamp
            && now - stamp < authorityPresenceTimeout;
    }
    inline bool recoveredClockCompatible(const SharedWorld& checkpoint, const WorldValues& proposal)
    {
        if (!validSharedWorld(checkpoint) || !validWorldValues(proposal)) return false;
        const double gap = worldHours(proposal) - worldHours(checkpoint.values);
        return gap >= 0.0 && gap <= maxWorldClockGap;
    }

    // Conservative acquisition fence for live cells. Never grant a new lease
    // over a known picked-up stack or divergent known container inventory.
    // Unknown/untracked objects are not reconstructed by this comparison.
    inline bool liveCellAcquisitionCompatible(const CellProgress& progress, const ObjectBatch& candidate)
    {
        if (!validCellProgress(progress) || !validObjectBatch(candidate) || candidate.cell != progress.cell)
            return false;
        if (!progress.archive) return true;
        for (const auto& previous : progress.archive->objects)
        {
            if (previous.contentFile == sharedDropFile) continue;
            const bool ground = previous.kind == ObjectKind::GroundItem;
            const bool container = previous.kind == ObjectKind::Container && previous.container.present;
            const bool lock = (previous.kind == ObjectKind::Container || previous.kind == ObjectKind::Door)
                && previous.door.present;
            if (!ground && !container && !lock) continue;
            const auto next = std::find_if(candidate.objects.begin(), candidate.objects.end(),
                [&](const auto& value) { return objectKey(value) == objectKey(previous); });
            if (next == candidate.objects.end())
            {
                if (ground && previous.count == 0) continue;
                return false;
            }
            if (next->kind != previous.kind || canonicalCellId(next->baseId) != canonicalCellId(previous.baseId))
                return false;
            if (ground && next->count > previous.count) return false;
            if (container && next->container != previous.container) return false;
            if (lock && (!next->door.present || next->door.locked != previous.door.locked
                || next->door.lockLevel != previous.door.lockLevel
                || (previous.door.trapKnown && (!next->door.trapKnown || next->door.trapArmed != previous.door.trapArmed)))) return false;
        }
        return true;
    }

    // An archive is evidence, not an instruction to create objects. Before granting a new
    // lease for a restored cell, require a complete local observation matching all retained
    // static records. For a complete archive, additional static records are also a conflict.
    inline bool recoveredCellCompatible(const CellProgress& progress, const ObjectBatch& candidate)
    {
        if (!validCellProgress(progress) || !progress.archive || !validObjectBatch(candidate)
            || candidate.cell != progress.cell || !candidate.complete) return false;
        std::map<ObjectKey, const ObjectState*> observed;
        for (const auto& value : candidate.objects)
            if (value.contentFile >= 0) observed.emplace(objectKey(value), &value);
        const auto& archive = *progress.archive;
        const auto staticCount = std::count_if(archive.objects.begin(), archive.objects.end(),
            [](const auto& value) { return value.contentFile >= 0; });
        if (archive.complete && observed.size() != static_cast<std::size_t>(staticCount)) return false;
        for (const auto& previous : archive.objects)
        {
            if (previous.contentFile == sharedDropFile) continue;
            const auto it = observed.find(objectKey(previous));
            if (it == observed.end()) return false;
            auto candidateState = *it->second;
            // Legacy archives did not record container lock metadata. Learn it
            // on the next validated lease rather than rejecting every old save.
            if (previous.kind == ObjectKind::Container && !previous.door.present) candidateState.door = {};
            if (!previous.door.trapKnown) candidateState.door.trapKnown = candidateState.door.trapArmed = false;
            if (!sameObjectState(previous, candidateState)) return false;
        }
        // Generated objects are never restored from an archive; ignore them for the static
        // comparison. The existing live object path still validates such observations.
        return true;
    }
}
