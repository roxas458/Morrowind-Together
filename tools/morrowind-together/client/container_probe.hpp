#pragma once
#include <apps/openmw/mwmp/ClientSession.hpp>
#include <chrono>
#include <iostream>
#include <thread>

namespace mwmp
{
    // Two independent CrabNet peers. Do not poll the guest after the final send:
    // the server commits, the guest disconnects, and recovery must be query-only.
    inline int runContainerProbe(bool restartServer = false)
    {
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;
        const auto cell = PlayerCell::interior("mt-shared-chest");
        const ClientManifest manifest{{"MT-test.esm", 3421780262u}};
        ClientSession host, guest;
        ObjectState box{0, 991, "mt-test-chest", ObjectKind::Container};
        box.container = {true, {{"mt-a", 9}, {"mt-b", 3}}};
        const auto join = [&](ClientSession& peer, const char* name) {
            return peer.connect(35675, manifest, name) == 0 && peer.publishSnapshot(cell, {}, {})
                && peer.publishInventory({});
        };
        if (!join(host, "BoxHost") || !join(guest, "BoxGuest")) return 101;
        auto heartbeat = Clock::now();
        bool publishing = false;
        const auto wait = [&](auto ready, bool pollGuest = true) {
            const auto deadline = Clock::now() + 6s;
            while (Clock::now() < deadline)
            {
                if (!host.poll() || (pollGuest && !guest.poll())) return false;
                if (ready()) return true;
                if (publishing && Clock::now() >= heartbeat)
                {
                    // Deliberately replay the pre-transfer payload on a new owner sequence.
                    if (!host.publishObjects(cell, {box}, true)) return false;
                    heartbeat = Clock::now() + 600ms;
                }
                std::this_thread::sleep_for(5ms);
            }
            return false;
        };
        const auto shared = [&](ClientSession& peer) {
            return peer.sharedContainer(cell, objectKey(box), box.baseId);
        };
        const auto synced = [&](const InventoryItems& items) {
            return shared(host) && shared(guest) && shared(host)->container.items == items
                && shared(guest)->container.items == items;
        };
        if (!wait([&] { return host.worldReplayReady() && guest.worldReplayReady()
                && host.acknowledgedInventory().revision && guest.acknowledgedInventory().revision
                && host.cellProgress().contains(cell) && guest.cellProgress().contains(cell)
                && host.cellProgress().at(cell).visits == 2 && guest.cellProgress().at(cell).visits == 2; }))
            return 102;
        // Both openings leave before either client polls. A stale local roster
        // or a different displayed name must not let two players own one NPC.
        const DialogueValues talk{true, cell, 2, 713, "mt-speaker"};
        auto alias = talk;
        alias.baseId = "mt-other-name";
        if (!host.publishDialogue(talk, true) || !guest.publishDialogue(alias, true)
            || !wait([&] { return host.acknowledgedDialogue().revision && guest.acknowledgedDialogue().revision; })
            || host.hasDialogueGrant(talk) == guest.hasDialogueGrant(alias)) return 112;
        auto& winner = host.hasDialogueGrant(talk) ? host : guest;
        auto& waiting = host.hasDialogueGrant(talk) ? guest : host;
        if (waiting.acknowledgedDialogue().values.active
            || !wait([&] { return winner.publishDialogue({}) && !winner.acknowledgedDialogue().values.active
                    && !waiting.isDialogueFresh(winner.localPlayerId()); })
            || !wait([&] { return waiting.publishDialogue(talk) && waiting.hasDialogueGrant(talk); })
            || !wait([&] { return waiting.publishDialogue({}) && !waiting.acknowledgedDialogue().values.active; }))
            return 113;
        std::cout << "MT_DIALOGUE_CONTENTION_OK" << std::endl;
        // An offer must leave the old publisher active. Start a fight before
        // acknowledgement, then return to idle and complete a fresh handoff.
        NpcState actor{2, 713, "mt-speaker"};
        actor.statistics.present = true;
        actor.statistics.dynamics[0].current = 10.f;
        const auto hostState = [&] {
            const auto it = guest.npcSnapshots().find({host.localPlayerId(), cell});
            return host.hasLocalNpcAuthority(cell) && guest.hasRemoteNpcAuthority(cell)
                && it != guest.npcSnapshots().end() && it->second.actors == std::vector<NpcState>{actor};
        };
        if (!guest.publishStatistics({}) || !host.publishNpcs(cell, {actor}, true)
            || !wait([&] { return hostState() && guest.acknowledgedStatistics().revision; })) return 114;
        const auto offer = [&] {
            std::optional<ClientSession::CombatGrant> grant;
            if (!guest.requestNpcCombat(cell, 2, 713, actor.baseId)
                || !wait([&] { grant = guest.takeNpcCombatGrant(); return grant.has_value(); })
                || grant->confirmed || !hostState()) return std::optional<ClientSession::CombatGrant>{};
            return grant;
        };
        const auto interrupted = offer();
        if (!interrupted) return 115;
        const auto publishChange = [&] {
            std::this_thread::sleep_for(125ms);
            return host.publishNpcs(cell, {actor}, true) && wait(hostState);
        };
        actor.combat.engaged = true;
        if (!publishChange() || guest.confirmNpcCombatGrant(*interrupted)
            || guest.requestNpcCombat(cell, 2, 713, actor.baseId)) return 116;
        actor.combat.engaged = false;
        if (!publishChange()) return 117;
        std::this_thread::sleep_for(550ms);
        const auto pending = offer();
        if (!pending) return 118;
        actor.position[0] = 17.f;
        if (!publishChange() || !guest.confirmNpcCombatGrant(*pending)
            || guest.confirmNpcCombatGrant(*pending)) return 119;
        std::optional<ClientSession::CombatGrant> committed;
        if (!wait([&] {
                if (!committed) committed = guest.takeNpcCombatGrant();
                return committed && host.hasRemoteNpcAuthority(cell);
            }) || !committed->confirmed || committed->claim != pending->claim
            || committed->seed.actors != std::vector<NpcState>{actor}
            || guest.hasLocalNpcAuthority(cell) || !guest.isNpcHandoffPending(cell)) return 120;
        guest.finishNpcCombatGrant(*committed);
        if (!guest.hasLocalNpcAuthority(cell) || guest.takeNpcCombatGrant()
            || guest.confirmNpcCombatGrant(*committed)) return 121;
        std::cout << "MT_NPC_TWO_PHASE_HANDOFF_OK" << std::endl;
        publishing = true;
        if (!wait([&] { return synced(box.container.items); })) return 103;
        const auto send = [&](ClientSession& peer, ContainerOp op, unsigned count) {
            return shared(peer) && peer.requestContainerTransfer(cell, *shared(peer), op,
                op == ContainerOp::TakeAll ? "" : "mt-a", count, peer.acknowledgedInventory().items);
        };
        const auto done = [](ClientSession& peer) {
            return peer.pendingTransfer() && transferSettled(peer.pendingTransfer()->status);
        };
        const auto accepted = [](ClientSession& peer) {
            return peer.pendingTransfer() && peer.pendingTransfer()->status == TransferStatus::Accepted;
        };
        if (!send(host, ContainerOp::Take, 2) || !send(guest, ContainerOp::Take, 2)
            || send(guest, ContainerOp::Take, 2)
            || !wait([&] { return done(host) && done(guest) && synced({{"mt-a", 7}, {"mt-b", 3}}); })
            || accepted(host) == accepted(guest)) return 104;
        const bool hostWon = accepted(host);
        if ((hostWon ? guest : host).pendingTransfer()->status != TransferStatus::Conflict) return 105;
        host.finishTransfer();
        guest.finishTransfer();
        if (!send(guest, ContainerOp::Take, 2)
            || !wait([&] { return accepted(guest) && synced({{"mt-a", 5}, {"mt-b", 3}}); })) return 106;
        guest.finishTransfer();
        unsigned reservations = 0;
        const auto deposit = [&](unsigned count, bool available) {
            return shared(guest) && guest.requestContainerTransfer(cell, *shared(guest), ContainerOp::Put, "mt-a",
                count, guest.acknowledgedInventory().items, [&] { ++reservations; return available; });
        };
        if (deposit(9999, true) || reservations || deposit(1, false) || reservations != 1
            || guest.pendingTransfer() || !deposit(1, true) || deposit(1, true) || reservations != 2
            || !wait([&] { return accepted(guest) && synced({{"mt-a", 6}, {"mt-b", 3}}); })) return 107;
        guest.finishTransfer();
        const auto guestCount = hostWon ? 1u : 3u;
        if (guest.acknowledgedInventory().items != InventoryItems{{"mt-a", guestCount}}) return 108;
        if (!send(guest, ContainerOp::TakeAll, 0)
            || !wait([&] { return shared(host) && shared(host)->container.items.empty(); }, false)) return 109;
        guest.disconnect();
        if (restartServer)
        {
            // The test runner terminates its private process, then starts a
            // fresh one on the same save. The client never resends Take All.
            host.disconnect();
            std::cout << "MT_READY_FOR_SERVER_RESTART" << std::endl;
            std::string command;
            if (!std::getline(std::cin, command) || command != "resume") return 122;
            if (guest.reconnect() || !guest.publishSnapshot(cell, {}, {})) return 123;
            const auto deadline = Clock::now() + 8s;
            while (Clock::now() < deadline && !done(guest))
            {
                if (!guest.poll()) return 124;
                std::this_thread::sleep_for(5ms);
            }
            const auto progress = guest.cellProgress().find(cell);
            if (!accepted(guest) || !guest.worldWasRecovered() || progress == guest.cellProgress().end()
                || !progress->second.archive || guest.pendingTransfer()->plan.inventory.items
                    != InventoryItems{{"mt-a", guestCount + 6}, {"mt-b", 3}}) return 125;
            const auto* restored = findContainer(*progress->second.archive, objectKey(box), box.baseId);
            if (!restored || !restored->container.items.empty()) return 126;
            guest.finishTransfer();
            if (guest.pendingTransfer()) return 127;
            std::cout << "MT_RECEIPT_AFTER_RESTART_OK" << std::endl;
            return 0;
        }
        if (guest.reconnect() || !guest.publishSnapshot(cell, {}, {})
            || !wait([&] { return accepted(guest) && synced({}); })
            || guest.pendingTransfer()->plan.inventory.items != InventoryItems{{"mt-a", guestCount + 6}, {"mt-b", 3}})
            return 110;
        guest.finishTransfer();
        if (guest.pendingTransfer() || send(host, ContainerOp::TakeAll, 0)) return 111;
        std::cout << "MT_CONTAINER_CONFLICT_AND_RECOVERY_OK" << std::endl;
        // The recovered receipt was settled against the original connection.
        // Publish the simulated native bag on the new transport before placing.
        const InventoryItems recoveredBag{{"mt-a", guestCount + 6}, {"mt-b", 3}};
        if (!wait([&] { return guest.publishInventory(recoveredBag)
                && guest.acknowledgedInventory().revision && guest.acknowledgedInventory().items == recoveredBag; })) return 130;
        // Guest drop is persisted independently of the host's stale snapshots.
        const auto revision = guest.cellProgress().at(cell).revision;
        ObjectState placed{sharedDropFile, static_cast<std::uint32_t>(revision + 1), "mt-a", ObjectKind::GroundItem};
        const auto key = objectKey(placed);
        if (!guest.requestContainerTransfer(cell, placed, ContainerOp::GroundDrop, "mt-a", 1,
                guest.acknowledgedInventory().items, [] { return true; })
            || !wait([&] { return accepted(guest) && host.sharedGroundStack(cell, key, "mt-a")
                && guest.sharedGroundStack(cell, key, "mt-a"); })) return 128;
        guest.finishTransfer();
        if (!host.requestContainerTransfer(cell, *host.sharedGroundStack(cell, key, "mt-a"), ContainerOp::GroundTake,
                "mt-a", 1, host.acknowledgedInventory().items)
            || !wait([&] { return accepted(host) && !host.sharedGroundStack(cell, key, "mt-a")
                && !guest.sharedGroundStack(cell, key, "mt-a"); })) return 129;
        host.finishTransfer();
        std::cout << "MT_SHARED_DROP_TWO_PEER_OK" << std::endl;
        return 0;
    }
}
