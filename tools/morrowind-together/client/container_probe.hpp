#pragma once
#include <apps/openmw/mwmp/ClientSession.hpp>
#include <chrono>
#include <iostream>
#include <thread>

namespace mwmp
{
    // Two independent CrabNet peers. Do not poll the guest after the final send:
    // the server commits, the guest disconnects, and recovery must be query-only.
    inline int runContainerProbe()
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
        publishing = true;
        if (!wait([&] { return synced(box.container.items); })) return 103;
        const auto send = [&](ClientSession& peer, ContainerOp op, unsigned count) {
            return shared(peer) && peer.requestContainerTransfer(cell, *shared(peer), op,
                op == ContainerOp::TakeAll ? "" : "mt-a", count, peer.acknowledgedInventory().items);
        };
        const auto done = [](ClientSession& peer) {
            return peer.pendingTransfer() && peer.pendingTransfer()->status != TransferStatus::Request;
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
        if (!send(guest, ContainerOp::Put, 1)
            || !wait([&] { return accepted(guest) && synced({{"mt-a", 6}, {"mt-b", 3}}); })) return 107;
        guest.finishTransfer();
        const auto guestCount = hostWon ? 1u : 3u;
        if (guest.acknowledgedInventory().items != InventoryItems{{"mt-a", guestCount}}) return 108;
        if (!send(guest, ContainerOp::TakeAll, 0)
            || !wait([&] { return shared(host) && shared(host)->container.items.empty(); }, false)) return 109;
        guest.disconnect();
        if (guest.reconnect() || !guest.publishSnapshot(cell, {}, {})
            || !wait([&] { return accepted(guest) && synced({}); })
            || guest.pendingTransfer()->plan.inventory.items != InventoryItems{{"mt-a", guestCount + 6}, {"mt-b", 3}})
            return 110;
        guest.finishTransfer();
        if (guest.pendingTransfer() || send(host, ContainerOp::TakeAll, 0)) return 111;
        std::cout << "MT_CONTAINER_CONFLICT_AND_RECOVERY_OK" << std::endl;
        return 0;
    }
}
