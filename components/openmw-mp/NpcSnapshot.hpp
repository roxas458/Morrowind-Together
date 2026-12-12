#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/openmw-mp/NpcStatistics.hpp>
#include <components/openmw-mp/NpcCombat.hpp>
#include <components/openmw-mp/NpcTargetPolicy.hpp>
#include <vector>
#include <chrono>
#include <cmath>

namespace mwmp
{
    // ESM3 content reference or publisher-local generated reference (contentFile == -1).
    struct NpcState
    {
        std::int32_t contentFile = -1;
        std::uint32_t reference = 0;
        std::string baseId;
        std::array<float, 3> position{}, rotation{};
        MotionGroup motion = MotionGroup::Idle;
        float motionSpeed = 1.f;
        NpcStatistics statistics;
        NpcCombat combat;
        RemotePlayerId targetPlayer = 0; // Observed native target; never an AI command.
        bool grounded = false;
        bool operator==(const NpcState&) const = default;
    };
    inline bool validNpcState(const NpcState& actor)
    {
        if (actor.contentFile < -1 || actor.contentFile >= 1000 || !actor.reference
            || actor.baseId.empty() || actor.baseId.size() > 128 || actor.baseId.find('\0') != std::string::npos
            || (actor.grounded && !groundMotion(actor.motion))
            || static_cast<unsigned>(actor.motion) >= motionNames.size()
            || !std::isfinite(actor.motionSpeed) || actor.motionSpeed < 0.1f || actor.motionSpeed > 4.f) return false;
        for (float f : actor.position) if (!std::isfinite(f) || std::abs(f) > 1e8f) return false;
        for (float f : actor.rotation) if (!std::isfinite(f) || std::abs(f) > 1000.f) return false;
        return validNpcStatistics(actor.statistics) && validNpcCombat(actor.combat)
            && (!actor.targetPlayer || (actor.combat.engaged && actor.statistics.present && !actor.statistics.dead));
    }
    constexpr unsigned maxNpcStates = 32;
    inline bool npcCellInScope(const PlayerCell& center, const PlayerCell& cell)
    {
        if (!validCell(center) || !validCell(cell) || center.kind == CellKind::Unavailable) return false;
        if (center == cell) return true;
        if (center.kind != CellKind::Exterior || cell.kind != CellKind::Exterior || center.id != cell.id) return false;
        const auto dx = static_cast<std::int64_t>(center.x) - cell.x;
        const auto dy = static_cast<std::int64_t>(center.y) - cell.y;
        return dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1;
    }
    inline constexpr auto npcAuthorityTimeout = std::chrono::seconds(2);
    inline bool npcLeaseFresh(std::chrono::steady_clock::time_point received,
        std::chrono::steady_clock::time_point now)
    {
        return now >= received && now - received < npcAuthorityTimeout;
    }
    struct NpcBatch
    {
        std::uint32_t sequence = 0;
        PlayerCell cell;
        std::vector<NpcState> actors;
        bool complete = false; // Absence is meaningful only in a complete snapshot.
    };
    inline bool batchHasStaticNpc(const NpcBatch& batch, const NpcState& actor)
    {
        return actor.contentFile >= 0 && std::any_of(batch.actors.begin(), batch.actors.end(), [&](const auto& a) {
            return a.contentFile == actor.contentFile && a.reference == actor.reference;
        });
    }
    inline bool canMigrateNpc(const NpcBatch& source, const NpcBatch& destination, const NpcState& actor)
    {
        return source.complete && source.cell != destination.cell && source.cell.kind == CellKind::Exterior
            && npcCellInScope(source.cell, destination.cell) && actor.contentFile >= 0
            && !batchHasStaticNpc(source, actor) && batchHasStaticNpc(destination, actor);
    }
}
