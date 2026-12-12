#include <components/openmw-mp/NpcPoseTimeline.hpp>
#include <components/openmw-mp/Packets/Actor/NpcSnapshot.hpp>
#include <components/openmw-mp/PlayerSnapshotTraffic.hpp>
#include <iostream>

int main()
{
    using namespace mwmp;
    if (!npcPoseTimelineSelfTest() || !interpolationSelfTest() || !playerSnapshotTrafficTest()) return 1;
    const auto cell = PlayerCell::interior("mt-steps");
    PlayerSnapshot player{1, cell};
    player.appearance.scale = 1.15f;
    player.motion.grounded = true;
    RakNet::BitStream encoded;
    unsigned char id{};
    RakNet::RakNetGUID sender;
    PlayerSnapshot read;
    if (!writeSnapshot(encoded, sender, player) || !encoded.Read(id) || id != ID_MT_PLAYER_SNAPSHOT
        || !encoded.Read(sender) || !readSnapshot(encoded, read) || !samePlayerSnapshotState(player, read)) return 2;
    NpcState actor{1, 3, "mod-npc"};
    actor.grounded = true;
    NpcBatch batch{1, cell, {actor}, true}, remote;
    RakNet::BitStream packet;
    if (!writeNpcBatch(packet, sender, batch) || !packet.Read(id) || id != ID_MT_NPC_SNAPSHOT
        || !packet.Read(sender) || !readNpcBatch(packet, remote) || remote.actors != batch.actors) return 3;
    actor.motion = MotionGroup::SwimIdle;
    if (validNpcState(actor)) return 4;
    auto bad = player;
    bad.motion.group = MotionGroup::Jump;
    if (validSnapshot(bad)) return 5;
    bad = player;
    bad.appearance.scale = std::numeric_limits<float>::quiet_NaN();
    if (validSnapshot(bad)) return 6;
    // Alternating arrival jitter, a dropped sample every fifth update, and stale arrivals.
    for (const int fps : {10, 30, 60, 144})
    {
        PlayerPoseInterpolator avatar;
        NpcPoseTrack track;
        NetworkPose current{};
        float previous = 0.f, lastActor = 0.f;
        player.position = {};
        player.sequence = 1;
        avatar.reset(player);
        for (int frame = 1; frame <= fps * 60; ++frame)
        {
            const unsigned tick = (frame * 1000 / fps + (frame % 2 ? 12 : 0)) / 100;
            if (tick % 5 && tick + 1 > player.sequence)
            {
                player.sequence = tick + 1;
                player.position[0] = tick * 8.f;
            }
            const float dt = 1.f / fps;
            auto next = avatar.update(player, dt);
            current = track.update(current, {player.position, {}, true}, player.sequence, dt);
            if (next.position[0] < previous || current.position[0] < lastActor
                || next.position[0] > player.position[0] || current.position[0] > player.position[0]) return 7;
            previous = next.position[0];
            lastActor = current.position[0];
            if (frame % 13 == 0 && player.sequence > 1)
            {
                auto stale = player;
                --stale.sequence;
                stale.position[0] = 0;
                if (avatar.update(stale, 0).position != next.position
                    || track.update(current, {}, stale.sequence, 0).position != current.position) return 8;
            }
        }
        if (avatar.update(player, 0.25f).position != player.position
            || track.update(current, {player.position, {}, true}, player.sequence, 0.25f).position != player.position)
            return 9;
    }
    std::cout << "MT_POSE_LOSS_AND_JITTER_OK\n";
}
