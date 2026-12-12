#pragma once
#include <components/openmw-mp/ContainerSnapshot.hpp>
#include <components/openmw-mp/GameplayCompatibility.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadench.hpp>
#include "../mwmechanics/spellutil.hpp"
#include <limits>
#include <set>
#include "../mwbase/environment.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/manualref.hpp"

namespace mwmp
{
    inline std::optional<std::string> nativeStackKey(const MWWorld::ConstPtr& item)
    {
        if (item.isEmpty() || !simpleContainerItemType(item.getType())) return std::nullopt;
        if (item.getType() == ESM::REC_BOOK)
        {
            const auto& data = item.get<ESM::Book>()->mBase->mData;
            if (!ordinaryBook(data.mIsScroll != 0, data.mSkillId)) return std::nullopt;
        }
        const auto& ref = item.getCellRef();
        const auto id = ref.getRefId();
        const auto& esm = *MWBase::Environment::get().getESMStore();
        const auto& cls = item.getClass();
        if (!id.is<ESM::StringRefId>() || !simpleContainerItemType(esm.findStatic(id))
            || (cls.isGold(item) && id != MWWorld::ContainerStore::sGoldId)
            || !cls.getScript(item).empty() || !ref.getOwner().empty() || !ref.getFaction().empty()
            || !ref.getGlobalVariable().empty() || item.getRefData().getCustomData()
            || item.getRefData().getLuaScripts()) return std::nullopt;
        ItemInstance v{canonicalInventoryId(id.toString()), {}};
        if (cls.hasItemHealth(item))
        {
            const int maximum = cls.getItemMaxHealth(item);
            const int raw = ref.getCharge();
            v.remainder = ref.getChargeIntRemainder();
            if (maximum < 0 || raw < -1 || raw > maximum) return std::nullopt;
            // Native stacks merge fully repaired items. Canonicalize full state;
            // a nonzero fractional remainder at full health cannot be represented safely.
            if (raw == -1 || raw == maximum)
            {
                if (v.remainder != 0.f) return std::nullopt;
            }
            else v.condition = raw;
        }
        else if (ref.getCharge() != -1 || ref.getChargeIntRemainder() != 0.f) return std::nullopt;
        const auto enchant = cls.getEnchantment(item);
        const float charge = ref.getEnchantmentCharge();
        if (!enchant.empty())
        {
            const auto* record = esm.get<ESM::Enchantment>().search(enchant);
            if (!record) return std::nullopt;
            const float maximum = static_cast<float>(MWMechanics::getEnchantmentCharge(*record));
            if (!std::isfinite(charge) || (charge != -1.f && (charge < 0.f || charge > maximum))) return std::nullopt;
            if (charge != -1.f && charge != maximum) v.enchantment = charge;
        }
        else if (charge != -1.f) return std::nullopt;
        const auto soul = ref.getSoul();
        if (!soul.empty())
        {
            if (item.getType() != ESM::REC_MISC || cls.isGold(item) || !soul.is<ESM::StringRefId>()
                || esm.findStatic(soul) != ESM::REC_CREA) return std::nullopt;
            v.soul = canonicalInventoryId(soul.toString());
        }
        if (cls.isGold(item) && (v.condition != -1 || v.enchantment != -1.f || !v.soul.empty())) return std::nullopt;
        return encodeItemInstance(v);
    }

    inline bool simpleContainerItem(const MWWorld::ConstPtr& item)
    {
        const auto key = nativeStackKey(item);
        return key && !key->starts_with(itemVariantPrefix);
    }

    // Configure a detached manual reference before copying it into a real
    // store/scene. Validate against native records and canonical capture.
    inline bool configureNativeStack(const MWWorld::Ptr& ptr, const std::string& key)
    {
        const auto instance = decodeItemInstance(key);
        if (!instance || ptr.isEmpty() || ptr.isInCell() || ptr.getContainerStore()) return false;
        if (canonicalInventoryId(ptr.getCellRef().getRefId().toString()) != instance->base) return false;
        auto& ref = ptr.getCellRef();
        ref.setCharge(instance->condition);
        ref.setChargeIntRemainder(instance->remainder);
        ref.setEnchantmentCharge(instance->enchantment);
        if (!instance->soul.empty()) ref.setSoul(ESM::RefId::stringRefId(instance->soul));
        return nativeStackKey(ptr) == key;
    }

    inline bool preflightNativeStack(const std::string& key)
    {
        const auto instance = decodeItemInstance(key);
        if (!instance) return false;
        const auto& esm = *MWBase::Environment::get().getESMStore();
        const auto id = ESM::RefId::stringRefId(instance->base);
        if (!simpleContainerItemType(esm.findStatic(id))) return false;
        MWWorld::ManualRef source(esm, id, 1);
        return configureNativeStack(source.getPtr(), key);
    }

    inline bool addNativeStack(MWWorld::ContainerStore& store, const std::string& key, int count)
    {
        const auto instance = decodeItemInstance(key);
        if (!instance || count <= 0 || !preflightNativeStack(key)) return false;
        const auto& esm = *MWBase::Environment::get().getESMStore();
        MWWorld::ManualRef source(esm, ESM::RefId::stringRefId(instance->base), count);
        if (!configureNativeStack(source.getPtr(), key)) return false;
        const auto added = store.add(source.getPtr(), count, false);
        return added != store.end() && nativeStackKey(*added) == key;
    }

    inline int removeNativeStack(MWWorld::ContainerStore& store, const std::string& key, int count)
    {
        int remaining = count;
        for (auto it = store.begin(); it != store.end() && remaining > 0; ++it)
            if (nativeStackKey(*it) == key)
                remaining -= store.remove(*it, remaining, false, false);
        return count - remaining;
    }

    inline bool simpleContainerRecord(const ESM::RefId& id)
    {
        const auto& esm = *MWBase::Environment::get().getESMStore();
        if (!id.is<ESM::StringRefId>() || !simpleContainerItemType(esm.findStatic(id))) return false;
        MWWorld::ManualRef item(esm, id, 1);
        return simpleContainerItem(item.getPtr());
    }

    // Validate every possible result, including nested leveled lists, before
    // allowing a randomly populated store into the ID/count-only protocol.
    inline bool eligibleLootRecord(const ESM::RefId& id, std::set<ESM::RefId>& ancestors, unsigned& budget)
    {
        if (!budget) return false;
        --budget;
        const auto& esm = *MWBase::Environment::get().getESMStore();
        if (esm.findStatic(id) != ESM::REC_LEVI) return simpleContainerRecord(id);
        if (ancestors.size() >= 16 || !ancestors.insert(id).second) return false;
        const auto* list = esm.get<ESM::ItemLevList>().search(id);
        bool valid = list != nullptr;
        if (list) for (const auto& entry : list->mList)
            if (!eligibleLootRecord(entry.mId, ancestors, budget)) { valid = false; break; }
        ancestors.erase(id);
        return valid;
    }

    inline bool hasLeveledLoot(const MWWorld::Ptr& ptr)
    {
        const auto& esm = *MWBase::Environment::get().getESMStore();
        for (const auto& entry : ptr.get<ESM::Container>()->mBase->mInventory.mList)
            if (esm.findStatic(entry.mItem) == ESM::REC_LEVI) return true;
        return false;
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
        std::set<ESM::RefId> ancestors;
        unsigned budget = 2048;
        for (const auto& entry : base->mInventory.mList)
            if (entry.mCount <= 0 || !eligibleLootRecord(entry.mItem, ancestors, budget)) return false;
        return true;
    }

    inline ContainerSnapshot captureContainerStore(const MWWorld::ContainerStore& store)
    {
        ContainerSnapshot result{true, {}};
        for (const auto& item : store)
        {
            const int count = item.getCellRef().getCount(false);
            if (count == 0) continue;
            const auto key = nativeStackKey(item);
            if (count < 0 || !key) return {};
            auto& total = result.items[*key];
            if (static_cast<std::uint64_t>(total) + static_cast<unsigned>(count) > maxContainerItemCount) return {};
            total += static_cast<unsigned>(count);
            if (result.items.size() > maxContainerEntries) return {};
        }
        return validContainerSnapshot(result) ? result : ContainerSnapshot{};
    }

    inline bool shareableContainerLock(const MWWorld::Ptr& ptr)
    {
        if (!eligibleNativeContainer(ptr)) return false;
        const auto& ref = ptr.getCellRef();
        return ref.getOwner().empty() && ref.getFaction().empty()
            && ref.getGlobalVariable().empty() && !ptr.getRefData().isDeletedByContentFile();
    }

    inline bool ordinarySharedContainer(const MWWorld::Ptr& ptr)
    { return shareableContainerLock(ptr) && !ptr.getCellRef().isLocked(); }

    // Only read deterministic, unowned lists. Do not initialize the store or
    // advance the world RNG when observing a previously untouched container.
    inline ContainerSnapshot initialContainerContents(const MWWorld::Ptr& ptr)
    {
        if (hasLeveledLoot(ptr)) return {}; // publish only the owner's resolved roll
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
        if (!shareableContainerLock(ptr)) return {};
        if (!ptr.getRefData().getCustomData()) return initialContainerContents(ptr);
        const auto& store = ptr.getClass().getContainerStore(ptr);
        if (!store.isResolved()) return initialContainerContents(ptr);
        return captureContainerStore(store);
    }
}
