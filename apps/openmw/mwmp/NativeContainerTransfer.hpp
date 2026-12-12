#pragma once
#include "ClientSession.hpp"
#include "NativeContainerSync.hpp"
#include "PlayerInventoryCapture.hpp"
#include "../mwbase/windowmanager.hpp"

namespace mwmp
{
    inline bool handleContainerAction(ClientSession& session, const MWWorld::Ptr& player,
        const MWWorld::Ptr& ptr, MWBase::MtContainerAction action, const MWWorld::Ptr& item, int count)
    {
        using Action = MWBase::MtContainerAction;
        const auto cell = captureCell(*ptr.getCell()->getCell());
        const auto ref = ptr.getCellRef().getRefNum();
        const auto* authoritative = session.sharedContainer(cell, {ref.mContentFile, ref.mIndex},
            ptr.getCellRef().getRefId().toString());
        const bool shared = ordinarySharedContainer(ptr);
        if (action == Action::Inspect)
            return shared && authoritative && captureNativeContainer(ptr).present;
        // Preserve the original owner-only path for stores that cannot be represented.
        // Never allow a guest to fall through to a local mutation, even at lease expiry.
        if (!shared && !shareableContainerLock(ptr) && session.hasLocalObjectAuthority(cell)) return false;
        const auto refuse = [](const char* reason) {
            MWBase::Environment::get().getWindowManager()->messageBox(reason);
            return true;
        };
        if (!shared || !authoritative || player.isEmpty() || session.pendingTransfer())
            return refuse("Morrowind Together: waiting for shared container state.");
        const auto box = captureObjectState(ptr, cell);
        const auto inventory = captureInventory(player);
        if (!box || !inventory || box->container != authoritative->container)
            return refuse("Morrowind Together: inventory changed or unsupported. Check the contents again.");
        const auto op = action == Action::TakeAll ? ContainerOp::TakeAll
            : action == Action::Put ? ContainerOp::Put : ContainerOp::Take;
        std::string id;
        if (op != ContainerOp::TakeAll)
        {
            const auto key = nativeStackKey(item);
            if (count < 1 || !key || item.getCellRef().getCount(false) < count)
                return refuse("Morrowind Together: this stack cannot be transferred.");
            id = *key;
            if (op == ContainerOp::Put)
            {
                auto& store = player.getClass().getInventoryStore(player);
                if (item.getContainerStore() != &store || store.isEquipped(item))
                    return refuse("Morrowind Together: unequip this item first.");
            }
            else if (item.getContainerStore() != &ptr.getClass().getContainerStore(ptr))
                return refuse("Morrowind Together: the selected stack changed.");
        }
        // Reserve only after both revisions, stack limits and the outgoing
        // packet have passed validation. A failed send restores the same ID.
        int reserved = 0;
        const auto reserve = [&] {
            auto& store = player.getClass().getInventoryStore(player);
            reserved = store.remove(item, count, false);
            return reserved == count;
        };
        const bool sent = session.requestContainerTransfer(cell, *box, op, id,
            static_cast<std::uint32_t>(count), *inventory, reserve);
        if (reserved > 0)
        {
            if (!sent)
            {
                MWWorld::ContainerStore& store = player.getClass().getInventoryStore(player);
                if (!addNativeStack(store, id, reserved))
                    throw std::runtime_error("[MT] Failed to restore reserved item instance");
            }
            MWBase::Environment::get().getWindowManager()->inventoryUpdated(player);
        }
        if (!sent)
            return refuse("Morrowind Together: transfer unavailable. Check stack limits and try again after sync.");
        return true;
    }

    // Both host and guest request the same server transaction. Never perform
    // a local inventory addition before the canonical world count is committed.
    inline bool handleGroundTake(ClientSession& session, const MWWorld::Ptr& player, const MWWorld::Ptr& ptr,
        std::optional<ObjectKey> sharedKey = std::nullopt)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || (!ptr.getCellRef().hasContentFile() && !sharedKey)
            || !ptr.getRefData().isEnabled()) return false;
        const auto key = nativeStackKey(ptr);
        if (!key || (!sharedKey && key->starts_with(itemVariantPrefix))) return false;
        const auto cell = captureCell(*ptr.getCell()->getCell());
        std::optional<ObjectState> object;
        if (sharedKey)
        {
            if (const auto* saved = session.sharedGroundStack(cell, *sharedKey, *key))
            {
                object = *saved;
                if (ptr.getCellRef().getCount() != static_cast<int>(saved->count)) return true;
            }
        }
        else object = captureObjectState(ptr, cell);
        if (!object || object->kind != ObjectKind::GroundItem) return sharedKey.has_value();
        const auto refuse = [](const char* reason) {
            MWBase::Environment::get().getWindowManager()->messageBox(reason);
            return true;
        };
        if (player.isEmpty() || !player.isInCell() || !session.isConnected() || session.pendingTransfer()
            || captureCell(*player.getCell()->getCell()) != cell)
            return refuse("Morrowind Together: wait for the pending pickup or world synchronization.");
        const auto* live = session.sharedGroundStack(cell, objectKey(*object), object->baseId);
        const auto inventory = captureInventory(player);
        if (!object->count || !live || live->count != object->count || !inventory)
            return refuse("Morrowind Together: item unavailable or waiting for the shared world state.");
        if (!session.requestContainerTransfer(cell, *object, ContainerOp::GroundTake,
                *key, object->count, *inventory))
            return refuse("Morrowind Together: pickup waiting for inventory synchronization. Try again.");
        return true;
    }

    inline bool handleGroundDrop(ClientSession& session, const MWWorld::Ptr& player, const MWWorld::Ptr& item,
        int count, const ESM::Position& position)
    {
        const auto refuse = [](const char* reason) {
            MWBase::Environment::get().getWindowManager()->messageBox(reason);
            return true;
        };
        const auto stackKey = nativeStackKey(item);
        if (!stackKey) return false;
        if (player.isEmpty() || !player.isInCell() || count <= 0 || count > item.getCellRef().getCount(false)
            || !session.isConnected() || session.pendingTransfer()) return refuse("[MT] Wait for the shared inventory.");
        const auto cell = captureCell(*player.getCell()->getCell());
        const auto saved = session.cellProgress().find(cell);
        if (saved == session.cellProgress().end() || !saved->second.archive
            || saved->second.revision >= std::numeric_limits<std::uint32_t>::max()) return refuse("[MT] Waiting for cell state.");
        auto& store = player.getClass().getInventoryStore(player);
        if (item.getContainerStore() != &store || store.isEquipped(item)) return refuse("[MT] Unequip this item first.");
        const auto inventory = captureInventory(player);
        if (!inventory) return refuse("[MT] Unsupported inventory.");
        const auto& id = *stackKey;
        ObjectState drop{sharedDropFile, static_cast<std::uint32_t>(saved->second.revision + 1), id,
            ObjectKind::GroundItem, true, static_cast<std::uint32_t>(count)};
        for (unsigned i = 0; i < 3; ++i) drop.position[i] = position.pos[i];
        int reserved = 0;
        const auto reserve = [&] { reserved = store.remove(item, count, false); return reserved == count; };
        const bool sent = session.requestContainerTransfer(cell, drop, ContainerOp::GroundDrop, id,
            static_cast<std::uint32_t>(count), *inventory, reserve);
        if (!sent && reserved > 0 && !addNativeStack(store, id, reserved))
            throw std::runtime_error("[MT] Failed to restore reserved drop instance");
        if (reserved > 0) MWBase::Environment::get().getWindowManager()->inventoryUpdated(player);
        if (!sent) return refuse("[MT] Drop unavailable. Wait for synchronization or choose another location.");
        return true;
    }

    inline bool applyTransferReceipt(const MWWorld::Ptr& player, const ClientSession::PendingTransfer& transfer)
    {
        if (player.isEmpty()) return false;
        const auto credits = settlementCredits(transfer.request, transfer.plan, transfer.status);
        if (!credits) return false;
        if (credits->empty()) return true;
        MWWorld::ContainerStore& store = player.getClass().getInventoryStore(player);
        for (const auto& [id, delta] : *credits)
        {
            const auto instance = decodeItemInstance(id);
            if (!instance || !preflightNativeStack(id)
                || store.count(ESM::RefId::stringRefId(instance->base)) > std::numeric_limits<int>::max() - delta)
                return false;
        }
        for (const auto& [id, delta] : *credits) if (!addNativeStack(store, id, delta)) return false;
        MWBase::Environment::get().getWindowManager()->inventoryUpdated(player);
        return true;
    }
}
