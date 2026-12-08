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
        if (archive.complete && observed.size() != archive.objects.size()) return false;
        for (const auto& previous : archive.objects)
        {
            const auto it = observed.find(objectKey(previous));
            if (it == observed.end() || !sameObjectState(previous, *it->second)) return false;
        }
        // Generated objects are never restored from an archive; ignore them for the static
        // comparison. The existing live object path still validates such observations.
        return true;
    }
}
