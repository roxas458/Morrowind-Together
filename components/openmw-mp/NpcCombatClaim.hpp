#pragma once
#include <components/openmw-mp/NpcSnapshot.hpp>
#include <algorithm>
#include <limits>
#include <set>

namespace mwmp
{
    // Limited cell-ownership handoff. No arbitrary damage, movement commands
    // or remote execution is accepted from an attacking client.
    struct NpcCombatClaim
    {
        std::uint32_t sequence = 0;
        RemotePlayerId previousOwner = 0;
        PlayerCell cell;
        std::int32_t contentFile = -1;
        std::uint32_t reference = 0;
        std::string baseId;
        bool operator==(const NpcCombatClaim&) const = default;
    };
    inline bool validNpcCombatClaim(const NpcCombatClaim& claim)
    {
        return claim.sequence && claim.previousOwner && validCell(claim.cell)
            && claim.cell.kind != CellKind::Unavailable && claim.contentFile >= 0
            && claim.contentFile < 1000 && claim.reference && !claim.baseId.empty()
            && claim.baseId.size() <= 128 && claim.baseId.find('\0') == std::string::npos;
    }
    inline bool matchesCombatClaim(const NpcState& actor, const NpcCombatClaim& claim)
    {
        return actor.contentFile == claim.contentFile && actor.reference == claim.reference
            && canonicalCellId(actor.baseId) == canonicalCellId(claim.baseId);
    }
    // The global send sequence can advance in a neighboring cell while a
    // canonical handoff seed is in flight. A pending claim in this exact
    // cell also identifies a provisional local echo.
    inline constexpr bool provisionalNpcSeed(std::uint32_t received, std::uint32_t lastSent, bool pendingInCell)
    {
        return received != 0 && (received > lastSent || pendingInCell);
    }
    static_assert(provisionalNpcSeed(12, 14, true));
    static_assert(!provisionalNpcSeed(12, 14, false));
    static_assert(provisionalNpcSeed(15, 14, false));
    static_assert(!provisionalNpcSeed(0, 14, true));

    inline bool eligibleCombatHandoff(const NpcBatch& batch, const NpcCombatClaim& claim,
        const PlayerSnapshot& requester)
    {
        if (!validNpcCombatClaim(claim) || !batch.sequence || !batch.complete || batch.cell != claim.cell
            || requester.cell != claim.cell || batch.actors.empty() || batch.actors.size() > maxNpcStates) return false;
        std::set<std::pair<std::int32_t, std::uint32_t>> identities;
        for (const auto& actor : batch.actors)
            if (!identities.emplace(actor.contentFile, actor.reference).second) return false;
        // Do not interrupt an existing fight or move publisher-local generated
        // references to a different identity namespace.
        if (std::any_of(batch.actors.begin(), batch.actors.end(), [](const NpcState& actor) {
            return !validNpcState(actor) || actor.contentFile < 0 || !actor.statistics.present || actor.combat.engaged
                || !actor.combat.group.empty();
        })) return false;
        const auto actor = std::find_if(batch.actors.begin(), batch.actors.end(),
            [&](const auto& value) { return matchesCombatClaim(value, claim); });
        if (actor == batch.actors.end() || actor->statistics.dead) return false;
        float distanceSquared = 0.f;
        for (unsigned i = 0; i < 3; ++i)
        {
            if (!std::isfinite(requester.position[i])) return false;
            const float delta = actor->position[i] - requester.position[i];
            distanceSquared += delta * delta;
        }
        // Coarse same-cell guard, not a replacement for native hit detection.
        return distanceSquared <= 512.f * 512.f;
    }
    // Native preflight must also reject extra local actors, not merely resolve
    // every identity in the server seed. Local statistics may legitimately lag.
    inline bool sameHandoffIdentityRoster(const NpcBatch& canonical, const NpcBatch& local)
    {
        if (canonical.cell != local.cell || !canonical.complete || !local.complete
            || canonical.actors.empty() || canonical.actors.size() != local.actors.size()) return false;
        const auto uniqueStatic = [](const NpcBatch& batch) {
            std::set<std::pair<std::int32_t, std::uint32_t>> ids;
            for (const auto& actor : batch.actors)
                if (actor.contentFile < 0 || !actor.reference
                    || !ids.emplace(actor.contentFile, actor.reference).second) return false;
            return true;
        };
        return uniqueStatic(canonical) && uniqueStatic(local)
            && std::is_permutation(canonical.actors.begin(), canonical.actors.end(), local.actors.begin(),
                [](const NpcState& a, const NpcState& b) {
                    return a.contentFile == b.contentFile && a.reference == b.reference
                        && canonicalCellId(a.baseId) == canonicalCellId(b.baseId);
                });
    }
    // A publisher may move actors during the offer. Changing a static binding
    // or reviving/killing a member invalidates the receiver's native preflight.
    inline bool sameHandoffRoster(const NpcBatch& offered, const NpcBatch& current)
    {
        if (offered.cell != current.cell || !offered.complete || !current.complete
            || offered.actors.empty() || offered.actors.size() != current.actors.size()) return false;
        return std::is_permutation(offered.actors.begin(), offered.actors.end(), current.actors.begin(),
            [](const NpcState& a, const NpcState& b) {
                return a.contentFile == b.contentFile && a.reference == b.reference && a.baseId == b.baseId
                    && a.statistics.dead == b.statistics.dead;
            });
    }
    inline bool npcCombatClaimSelfTest()
    {
        NpcCombatClaim claim{1, 2, PlayerCell::interior("test"), 0, 7, "fixture"};
        NpcState npc;
        npc.contentFile = 0; npc.reference = 7; npc.baseId = "Fixture";
        npc.statistics.present = true; npc.statistics.dynamics[0].current = 10.f;
        NpcBatch batch{1, claim.cell, {npc}, true};
        PlayerSnapshot player; player.cell = claim.cell;
        if (!eligibleCombatHandoff(batch, claim, player)) return false;
        auto local = batch;
        local.actors.front().baseId = "fixture";
        local.actors.front().statistics.dead = true;
        if (!sameHandoffIdentityRoster(batch, local)) return false;
        local.complete = false;
        if (sameHandoffIdentityRoster(batch, local)) return false;
        local = batch; local.actors.front().contentFile = -1;
        if (sameHandoffIdentityRoster(batch, local)) return false;
        local = batch; local.actors.front().baseId = "different";
        if (sameHandoffIdentityRoster(batch, local)) return false;
        local = batch; local.actors.push_back(local.actors.front());
        if (sameHandoffIdentityRoster(batch, local) || sameHandoffIdentityRoster(local, local)) return false;
        local = batch; local.cell = PlayerCell::interior("other");
        if (sameHandoffIdentityRoster(batch, local)) return false;
        auto bad = batch; bad.complete = false;
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        bad = batch; bad.actors.push_back(bad.actors.front());
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        bad = batch; bad.sequence = 0;
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        bad = batch; bad.actors.front().combat.engaged = true;
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        bad = batch; bad.actors.front().statistics.dead = true;
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        bad = batch; bad.actors.front().contentFile = -1;
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        player.position[0] = 513.f;
        if (eligibleCombatHandoff(batch, claim, player)) return false;
        player.position[0] = 0.f;
        player.cell = PlayerCell::interior("other");
        if (eligibleCombatHandoff(batch, claim, player)) return false;
        player.cell = claim.cell;
        bad = batch; bad.actors.front().position[0] = std::numeric_limits<float>::quiet_NaN();
        if (eligibleCombatHandoff(bad, claim, player)) return false;
        claim.reference = 8;
        return !eligibleCombatHandoff(batch, claim, player);
    }
}
