#pragma once
#include "ClientSession.hpp"
#include "NativeContainerSync.hpp"
#include "PlayerInventoryCapture.hpp"
#include "../mwbase/windowmanager.hpp"

namespace mwmp
{
    inline MWWorld::Ptr transferablePlayerStack(MWWorld::InventoryStore& store,
        const ESM::RefId& id, int count)
    {
        for (const auto& item : store)
            if (item.getCellRef().getRefId() == id && item.getCellRef().getCount(false) >= count
                && simpleContainerItem(item) && !store.isEquipped(item))
                return item;
        return {};
    }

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
        if (!shared && session.hasLocalObjectAuthority(cell)) return false;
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
            if (count < 1 || !simpleContainerItem(item) || item.getCellRef().getCount(false) < count)
                return refuse("Morrowind Together: this stack cannot be transferred.");
            id = canonicalInventoryId(item.getCellRef().getRefId().toString());
            if (op == ContainerOp::Put)
            {
                auto& store = player.getClass().getInventoryStore(player);
                if (item.getContainerStore() != &store || store.isEquipped(item))
                    return refuse("Morrowind Together: unequip this item first.");
            }
            else if (item.getContainerStore() != &ptr.getClass().getContainerStore(ptr))
                return refuse("Morrowind Together: the selected stack changed.");
        }
        if (!session.requestContainerTransfer(cell, *box, op, id, static_cast<std::uint32_t>(count), *inventory))
            return refuse("Morrowind Together: transfer unavailable. Check stack limits and try again after sync.");
        return true;
    }

    // Only the requesting client receives the receipt. Revalidate the affected
    // stacks before applying any delta. Never replace an unrelated local inventory.
    inline bool applyTransferReceipt(const MWWorld::Ptr& player, const ClientSession::PendingTransfer& transfer)
    {
        if (player.isEmpty() || transfer.status != TransferStatus::Accepted) return false;
        auto& store = player.getClass().getInventoryStore(player);
        const auto current = captureInventory(player);
        if (!current) return false;
        for (const auto& [id, delta] : transfer.plan.playerDelta)
        {
            const auto before = transfer.before.find(id);
            const auto now = current->find(id);
            if ((before == transfer.before.end() ? 0u : before->second)
                != (now == current->end() ? 0u : now->second)) return false;
            const auto ref = ESM::RefId::stringRefId(id);
            if (!simpleContainerRecord(ref)
                || (delta < 0 && transferablePlayerStack(store, ref, -delta).isEmpty())) return false;
        }
        for (const auto& [id, delta] : transfer.plan.playerDelta)
        {
            const auto ref = ESM::RefId::stringRefId(id);
            if (delta > 0) static_cast<MWWorld::ContainerStore&>(store).add(ref, delta, false);
            else
            {
                const auto stack = transferablePlayerStack(store, ref, -delta);
                if (stack.isEmpty() || store.remove(stack, -delta, false) != -delta) return false;
            }
        }
        MWBase::Environment::get().getWindowManager()->inventoryUpdated(player);
        return true;
    }
}
