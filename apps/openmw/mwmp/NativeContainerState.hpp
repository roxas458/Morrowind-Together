#pragma once
#include <components/openmw-mp/ContainerSnapshot.hpp>
#include <components/openmw-mp/GameplayCompatibility.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadcont.hpp>
#include "../mwbase/environment.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/manualref.hpp"

namespace mwmp
{
    inline bool simpleContainerItem(const MWWorld::ConstPtr& item)
    {
        if (item.isEmpty() || !simpleContainerItemType(item.getType())) return false;
        if (item.getType() == ESM::REC_BOOK)
        {
            const auto& data = item.get<ESM::Book>()->mBase->mData;
            if (!ordinaryBook(data.mIsScroll != 0, data.mSkillId)) return false;
        }
        const auto& ref = item.getCellRef();
        const auto id = ref.getRefId();
        const auto& esm = *MWBase::Environment::get().getESMStore();
        return id.is<ESM::StringRefId>() && simpleContainerItemType(esm.findStatic(id))
            && (!item.getClass().isGold(item) || id == MWWorld::ContainerStore::sGoldId)
            && item.getClass().getScript(item).empty() && item.getClass().getEnchantment(item).empty()
            && ref.getSoul().empty() && ref.getOwner().empty() && ref.getFaction().empty()
            && ref.getGlobalVariable().empty() && ref.getCharge() == -1 && ref.getChargeIntRemainder() == 0.f
            && ref.getEnchantmentCharge() == -1.f && !item.getRefData().getCustomData()
            && !item.getRefData().getLuaScripts();
    }

    inline bool simpleContainerRecord(const ESM::RefId& id)
    {
        const auto& esm = *MWBase::Environment::get().getESMStore();
        if (!id.is<ESM::StringRefId>() || !simpleContainerItemType(esm.findStatic(id))) return false;
        MWWorld::ManualRef item(esm, id, 1);
        return simpleContainerItem(item.getPtr());
    }

    inline bool eligibleNativeContainer(const MWWorld::Ptr& ptr)
    {
        if (ptr.isEmpty() || ptr.getType() != ESM::REC_CONT || !ptr.isInCell()
            || !ptr.getCellRef().hasContentFile() || !ptr.getRefData().isEnabled()
            || ptr.getCellRef().getCount() <= 0 || !ptr.getClass().getScript(ptr).empty()
            || ptr.getRefData().getLuaScripts() || !ptr.getCellRef().getTrap().empty()) return false;
        const auto* base = ptr.get<ESM::Container>()->mBase;
        if (base->mFlags & (ESM::Container::Organic | ESM::Container::Respawn)) return false;
        if (canonicalInventoryId(ptr.getCellRef().getRefId().toString()) == "stolen_goods") return false;
        for (const auto& entry : base->mInventory.mList)
            if (entry.mCount <= 0 || !simpleContainerRecord(entry.mItem)) return false;
        return true;
    }

    inline ContainerSnapshot captureContainerStore(const MWWorld::ContainerStore& store)
    {
        ContainerSnapshot result{true, {}};
        for (const auto& item : store)
        {
            const int count = item.getCellRef().getCount(false);
            if (count == 0) continue;
            if (count < 0 || !simpleContainerItem(item)) return {};
            auto& total = result.items[canonicalInventoryId(item.getCellRef().getRefId().toString())];
            if (static_cast<std::uint64_t>(total) + static_cast<unsigned>(count) > maxContainerItemCount) return {};
            total += static_cast<unsigned>(count);
            if (result.items.size() > maxContainerEntries) return {};
        }
        return validContainerSnapshot(result) ? result : ContainerSnapshot{};
    }

    inline bool ordinarySharedContainer(const MWWorld::Ptr& ptr)
    {
        if (!eligibleNativeContainer(ptr)) return false;
        const auto& ref = ptr.getCellRef();
        return !ref.isLocked() && ref.getOwner().empty() && ref.getFaction().empty()
            && ref.getGlobalVariable().empty() && !ptr.getRefData().isDeletedByContentFile();
    }

    // Only read deterministic, unowned lists. Do not initialize the store or
    // advance the world RNG when observing a previously untouched container.
    inline ContainerSnapshot initialContainerContents(const MWWorld::Ptr& ptr)
    {
        ContainerSnapshot result{true, {}};
        for (const auto& entry : ptr.get<ESM::Container>()->mBase->mInventory.mList)
        {
            if (entry.mCount <= 0 || !entry.mItem.is<ESM::StringRefId>()) return {};
            auto& total = result.items[canonicalInventoryId(entry.mItem.toString())];
            if (static_cast<std::uint64_t>(total) + entry.mCount > maxContainerItemCount) return {};
            total += entry.mCount;
        }
        return validContainerSnapshot(result) ? result : ContainerSnapshot{};
    }

    inline ContainerSnapshot captureNativeContainer(const MWWorld::Ptr& ptr)
    {
        if (!ptr.getRefData().getCustomData())
            return ordinarySharedContainer(ptr) ? initialContainerContents(ptr) : ContainerSnapshot{};
        if (!eligibleNativeContainer(ptr)) return {};
        const auto& store = ptr.getClass().getContainerStore(ptr);
        if (!store.isResolved())
            return ordinarySharedContainer(ptr) ? initialContainerContents(ptr) : ContainerSnapshot{};
        return captureContainerStore(store);
    }
}
