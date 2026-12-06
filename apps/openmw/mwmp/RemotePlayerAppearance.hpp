#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadbody.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/debug/debuglog.hpp>
#include "../mwbase/environment.hpp"
#include "../mwclass/npc.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwrender/npcanimation.hpp"
#include <osg/PositionAttitudeTransform>
#include <memory>
#include <limits>
#include <algorithm>
#include <cmath>

namespace mwmp
{
    inline bool isCosmeticEquipment(unsigned type)
    {
        return type == ESM::Armor::sRecordId || type == ESM::Clothing::sRecordId
            || type == ESM::Weapon::sRecordId || type == ESM::Light::sRecordId;
    }

    inline PlayerAppearance captureAppearance(const MWWorld::Ptr& player, const MWRender::Animation* animation = nullptr)
    {
        PlayerAppearance result;
        if (player.isEmpty() || player.getType() != ESM::NPC::sRecordId) return result;
        const auto& base = *player.get<ESM::NPC>()->mBase;
        result.race = base.mRace.toString();
        result.head = base.mHead.toString();
        result.hair = base.mHair.toString();
        result.male = base.isMale();
        if (animation)
        {
            result.rightHandShown = animation->getWeaponsShown();
            result.leftHandShown = animation->getCarriedLeftShown();
        }
        static_assert(MWWorld::InventoryStore::Slots == 19);
        const auto& inv = player.getClass().getInventoryStore(player);
        for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
        {
            const auto iter = inv.getSlot(slot);
            if (iter != inv.end() && isCosmeticEquipment(iter->getType()))
                result.equipment[slot] = iter->getCellRef().getRefId().toString();
        }
        return result;
    }

    // CI only: choose a real body-slot record from the loaded fixture rather than inventing an ID.
    inline PlayerAppearance captureEquipmentFixture(const MWWorld::Ptr& player)
    {
        auto result = captureAppearance(player);
        result.equipment.fill({});
        const auto& store = *MWBase::Environment::get().getESMStore();
        const auto choose = [&](const auto& records) {
            for (const auto& record : records)
            {
                if (record.mId.empty() || record.mId.toString().size() > 128) continue;
                try
                {
                    MWWorld::ManualRef item(store, record.mId);
                    const auto slots = item.getPtr().getClass().getEquipmentSlots(item.getPtr());
                    for (int slot : slots.first)
                    {
                        if (slot < 0 || slot > MWWorld::InventoryStore::Slot_Belt) continue;
                        result.equipment[slot] = record.mId.toString();
                        return true;
                    }
                }
                catch (const std::exception&) {}
            }
            return false;
        };
        if (!choose(store.get<ESM::Clothing>()) && !choose(store.get<ESM::Armor>()))
            throw std::runtime_error("No clothing or armor record in graphical equipment fixture");
        return result;
    }

    // Lifetime ordering: animation dies before its detached reference and base record.
    class RemotePlayerAppearance
    {
        ESM::NPC mBase;
        MWWorld::LiveCellRef<ESM::NPC> mRef;
        osg::ref_ptr<MWRender::NpcAnimation> mAnimation;
        std::string mMotionGroup;
        MotionGroup mRequestedMotion = MotionGroup::Count;
        PlayerAppearance mIdentity;

        static std::array<std::string, 19> equippedIds(const MWWorld::InventoryStore& inv)
        {
            std::array<std::string, 19> ids{};
            for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
            {
                const auto item = inv.getSlot(slot);
                if (item != inv.end()) ids[slot] = item->getCellRef().getRefId().toString();
            }
            return ids;
        }

        void populateEquipment(MWWorld::InventoryStore& inv, const PlayerAppearance& appearance)
        {
            const auto& store = *MWBase::Environment::get().getESMStore();
            for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
            {
                if (appearance.equipment[slot].empty()) continue;
                try
                {
                    const auto id = ESM::RefId::stringRefId(appearance.equipment[slot]);
                    if (!isCosmeticEquipment(store.find(id))) continue;
                    MWWorld::ManualRef item(store, id);
                    inv.equipAppearancePreview(slot, item.getPtr());
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "MT remote cosmetic item skipped: " << e.what();
                }
            }
        }

        static ESM::NPC resolve(const PlayerAppearance& appearance)
        {
            const auto& store = *MWBase::Environment::get().getESMStore();
            if (appearance.race.empty()) throw std::runtime_error("Appearance not supplied");
            auto npc = *store.get<ESM::NPC>().find(ESM::RefId::stringRefId("Player"));
            npc.mRace = ESM::RefId::stringRefId(appearance.race);
            if (!store.get<ESM::Race>().search(npc.mRace)) throw std::runtime_error("Unknown remote race");
            auto part = [&](const std::string& id, int kind) -> ESM::RefId
            {
                if (id.empty()) return {};
                const auto ref = ESM::RefId::stringRefId(id);
                const auto* body = store.get<ESM::BodyPart>().search(ref);
                if (!body || body->mData.mPart != kind || body->mData.mType != ESM::BodyPart::MT_Skin
                    || body->mRace != npc.mRace)
                    throw std::runtime_error("Unknown or incompatible remote body part");
                return ref;
            };
            npc.mHead = part(appearance.head, ESM::BodyPart::MP_Head);
            npc.mHair = part(appearance.hair, ESM::BodyPart::MP_Hair);
            npc.setIsMale(appearance.male);
            npc.mInventory.mList.clear();
            npc.mSpells.mList.clear();
            npc.mScript = {};
            npc.mName = "Remote player";
            return npc;
        }

    public:
        RemotePlayerAppearance(const PlayerAppearance& appearance, osg::PositionAttitudeTransform& node,
                               Resource::ResourceSystem& resources)
            : mBase(resolve(appearance)), mRef(ESM::makeBlankCellRef(), &mBase), mIdentity(appearance)
        {
            const MWWorld::Ptr ptr(&mRef, nullptr);
            MWClass::Npc::initializeAppearancePreview(ptr);
            auto& inv = ptr.getClass().getInventoryStore(ptr);
            const auto& store = *MWBase::Environment::get().getESMStore();
            populateEquipment(inv, appearance);
            mAnimation = new MWRender::NpcAnimation(ptr, &node, &resources, true);
            if (!mAnimation->getObjectRoot() || mAnimation->getObjectRoot()->getNumChildren() == 0)
                throw std::runtime_error("Remote NPC has no model");
            mAnimation->setRemoteRenderOnly(true);
            mAnimation->showWeapons(appearance.rightHandShown);
            mAnimation->showCarriedLeft(appearance.leftHandShown);
            mAnimation->setAccumulation(osg::Vec3f(1.f, 1.f, 1.f));
            mAnimation->runAnimation(0.f);
            const auto& race = store.get<ESM::Race>().find(mBase.mRace)->mData;
            const float height = appearance.male ? race.mMaleHeight : race.mFemaleHeight;
            const float weight = appearance.male ? race.mMaleWeight : race.mFemaleWeight;
            node.setScale(osg::Vec3d(weight, weight, height));
        }

        bool matchesIdentity(const PlayerAppearance& appearance) const
        {
            return mIdentity.sameIdentity(appearance);
        }

        struct EquipmentChanges { unsigned added = 0, removed = 0; };

        EquipmentChanges updateEquipment(const PlayerAppearance& appearance, bool itemsChanged)
        {
            const MWWorld::Ptr ptr(&mRef, nullptr);
            auto& inv = ptr.getClass().getInventoryStore(ptr);
            const auto before = equippedIds(inv);
            auto* const skeleton = mAnimation->getObjectRoot();
            if (itemsChanged)
            {
                MWWorld::InventoryStore replacement;
                replacement.setPtr(ptr);
                populateEquipment(replacement, appearance);
                // Clear attached hand visuals before replacing their backing cosmetic inventory.
                mAnimation->showWeapons(false);
                mAnimation->showCarriedLeft(false);
                inv = std::move(replacement);
                mAnimation->updateParts();
            }
            mAnimation->showWeapons(appearance.rightHandShown);
            mAnimation->showCarriedLeft(appearance.leftHandShown);
            if (mAnimation->getObjectRoot() != skeleton)
                throw std::runtime_error("Cosmetic equipment unexpectedly replaced the skeleton");
            const auto after = equippedIds(inv);
            EquipmentChanges changes;
            for (std::size_t slot = 0; slot < before.size(); ++slot)
            {
                if (before[slot] == after[slot]) continue;
                if (!before[slot].empty()) ++changes.removed;
                if (!after[slot].empty()) ++changes.added;
            }
            return changes;
        }

        // Returns whether a real animation clock advanced, not merely a requested group.
        bool updateMotion(const PlayerMotion& motion, float dt)
        {
            const auto index = static_cast<unsigned>(motion.group);
            if (index >= motionNames.size()) return false;
            if (motion.group != mRequestedMotion)
            {
                mRequestedMotion = motion.group;
                const auto desired = motionNames[index];
                std::string next;
                if (mAnimation->hasAnimation(desired)) next = desired;
                else if (desired.starts_with("run"))
                {
                    const auto walk = std::string("walk") + std::string(desired.substr(3));
                    if (mAnimation->hasAnimation(walk)) next = walk;
                }
                else if (desired.starts_with("swimrun"))
                {
                    const auto walk = std::string("swimwalk") + std::string(desired.substr(7));
                    if (mAnimation->hasAnimation(walk)) next = walk;
                }
                if (next.empty() && mAnimation->hasAnimation("idle")) next = "idle";
                if (next != mMotionGroup)
                {
                    if (!mMotionGroup.empty()) mAnimation->disable(mMotionGroup);
                    mMotionGroup = std::move(next);
                    if (!mMotionGroup.empty())
                        mAnimation->play(mMotionGroup, 1, MWRender::BlendMask_All, false, motion.speed,
                                         "start", "stop", 0.f, std::numeric_limits<std::uint32_t>::max(), true);
                }
            }
            if (!mMotionGroup.empty())
                mAnimation->adjustSpeedMult(mMotionGroup, motion.speed);
            const float alpha = 1.f - std::exp(-12.f * std::clamp(dt, 0.f, 0.2f));
            const auto smooth = [alpha](float previous, float target) { return previous + (target - previous) * alpha; };
            mAnimation->setHeadYaw(smooth(mAnimation->getHeadYaw(), motion.headYaw));
            mAnimation->setHeadPitch(smooth(mAnimation->getHeadPitch(), motion.headPitch));
            mAnimation->setUpperBodyYawRadians(smooth(mAnimation->getUpperBodyYawRadians(), motion.upperBodyYaw));
            mAnimation->setLegsYawRadians(smooth(mAnimation->getLegsYawRadians(), motion.legsYaw));
            mAnimation->setBodyPitchRadians(smooth(mAnimation->getBodyPitchRadians(), motion.bodyPitch));
            float before = 0.f, after = 0.f;
            const bool active = !mMotionGroup.empty() && mAnimation->getInfo(mMotionGroup, &before);
            // The returned root movement is deliberately ignored; network transforms own translation.
            mAnimation->runAnimation(std::clamp(dt, 0.f, 0.2f));
            return active && mAnimation->getInfo(mMotionGroup, &after) && std::abs(after - before) > 0.00001f;
        }
    };
}
