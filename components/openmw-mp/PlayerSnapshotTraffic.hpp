#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <chrono>

namespace mwmp
{
    // Exact equality only: no loss of small movements, equipment or animation changes.
    inline constexpr auto playerSnapshotHeartbeat = std::chrono::milliseconds(500);
    inline bool samePlayerSnapshotState(const PlayerSnapshot& a, const PlayerSnapshot& b)
    {
        const auto& x = a.motion;
        const auto& y = b.motion;
        return a.cell == b.cell && a.position == b.position && a.rotation == b.rotation
            && a.appearance == b.appearance && x.group == y.group && x.grounded == y.grounded && x.speed == y.speed
            && x.headYaw == y.headYaw && x.headPitch == y.headPitch && x.upperBodyYaw == y.upperBodyYaw
            && x.legsYaw == y.legsYaw && x.bodyPitch == y.bodyPitch && x.combat == y.combat;
    }
    inline bool playerSnapshotDue(const PlayerSnapshot& previous, const PlayerSnapshot& next,
        std::chrono::steady_clock::time_point sent, std::chrono::steady_clock::time_point now, bool replayReady)
    {
        return !replayReady || !previous.sequence || now < sent || now - sent >= playerSnapshotHeartbeat
            || !samePlayerSnapshotState(previous, next);
    }
    inline bool playerSnapshotTrafficTest()
    {
        using namespace std::chrono;
        const auto start = steady_clock::time_point{};
        PlayerSnapshot previous;
        previous.sequence = 1;
        previous.cell = PlayerCell::interior("mt-traffic");
        auto next = previous;
        next.sequence = 2;
        const auto early = start + milliseconds(100);
        const auto due = [&](const PlayerSnapshot& state) { return playerSnapshotDue(previous, state, start, early, true); };
        if (due(next) || !playerSnapshotDue(previous, next, start, early, false)
            || !playerSnapshotDue(previous, next, start, start + playerSnapshotHeartbeat, true)
            || !playerSnapshotDue({}, next, start, early, true)
            || !playerSnapshotDue(previous, next, early, start, true)) return false;
        auto changed = next; changed.position[0] = 0.001f; if (!due(changed)) return false;
        changed = next; changed.rotation[2] = 0.001f; if (!due(changed)) return false;
        changed = next; changed.cell = {}; if (!due(changed)) return false;
        changed = next; changed.appearance.equipment[0] = "fixture"; if (!due(changed)) return false;
        changed = next; changed.appearance.rightHandShown = true; if (!due(changed)) return false;
        changed = next; changed.motion.group = MotionGroup::WalkForward; if (!due(changed)) return false;
        changed = next; changed.motion.grounded = true; if (!due(changed)) return false;
        changed = next; changed.appearance.scale = 1.2f; if (!due(changed)) return false;
        changed = next; changed.motion.headYaw = 0.01f; if (!due(changed)) return false;
        changed = next; changed.motion.speed = 1.1f; if (!due(changed)) return false;
        changed = next; changed.motion.bodyPitch = 0.01f; if (!due(changed)) return false;
        changed = next; changed.motion.combat = {true, "weapononehand", "start", "stop", 0.25f, 1.f};
        if (!due(changed)) return false;
        auto phase = changed; phase.motion.combat.phase = 0.5f;
        if (samePlayerSnapshotState(changed, phase) || samePlayerSnapshotState(changed, next)) return false;
        return true;
    }
}
