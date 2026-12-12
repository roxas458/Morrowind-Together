#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include "NativeContainerState.hpp"
#include <components/openmw-mp/NetworkInterpolation.hpp>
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

    // Metadata changes do not replace the detached cosmetic inventory or skeleton.
    inline std::string cosmeticBase(std::string_view key)
    {
        if (key.starts_with(itemVariantPrefix))
        {
            const auto v = decodeItemInstance(key);
            return v ? v->base : std::string{};
        }
        return canonicalInventoryId(key);
    }
    inline bool sameCosmeticEquipment(const PlayerAppearance& a, const PlayerAppearance& b)
    {
        for (unsigned i = 0; i < a.equipment.size(); ++i)
            if (cosmeticBase(a.equipment[i]) != cosmeticBase(b.equipment[i])) return false;
        return true;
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
        result.scale = player.getCellRef().getScale();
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
            {
                const auto key = nativeStackKey(*iter);
                result.equipment[slot] = key ? *key : iter->getCellRef().getRefId().toString();
            }
        }
        return result;
    }

    // CI-only deterministic plugin record, loaded through the normal ESM reader.
    inline PlayerAppearance captureEquipmentFixture(const MWWorld::Ptr& player)
    {
        auto result = captureAppearance(player);
        result.equipment.fill({});
        const auto& store = *MWBase::Environment::get().getESMStore();
        const auto id = ESM::RefId::stringRefId("mt_ci_equipment_shirt");
        if (result.race.empty() || !store.get<ESM::Clothing>().search(id))
            throw std::runtime_error("Missing player race or mt_equipment_fixture.esp shirt");
        MWWorld::ManualRef item(store, id);
        const auto slots = item.getPtr().getClass().getEquipmentSlots(item.getPtr());
        if (std::find(slots.first.begin(), slots.first.end(), MWWorld::InventoryStore::Slot_Shirt) == slots.first.end())
            throw std::runtime_error("Generated clothing record cannot occupy shirt slot");
        result.equipment[MWWorld::InventoryStore::Slot_Shirt] = id.toString();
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
        float mMotionSpeed = 1.f;
        PlayerAppearance mIdentity;
        NpcCombat mCombatVisual;
        bool mDead = false;
        std::string mDeathGroup, mLandingGroup;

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
                    const auto base = cosmeticBase(appearance.equipment[slot]);
                    if (base.empty()) continue;
                    const auto id = ESM::RefId::stringRefId(base);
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
            populateEquipment(inv, appearance);
            mAnimation = new MWRender::NpcAnimation(ptr, &node, &resources, true);
            if (!mAnimation->getObjectRoot() || mAnimation->getObjectRoot()->getNumChildren() == 0)
                throw std::runtime_error("Remote NPC has no model");
            mAnimation->setRemoteRenderOnly(true);
            mAnimation->showWeapons(appearance.rightHandShown);
            mAnimation->showCarriedLeft(appearance.leftHandShown);
            // Match native actor animation: remove horizontal root motion,
            // but preserve the skeleton's authored vertical root offset.
            // Resetting Z to zero can sink the body below the foot origin.
            mAnimation->setAccumulation(osg::Vec3f(1.f, 1.f, 0.f));
            mAnimation->runAnimation(0.f);
            osg::Vec3f scale(appearance.scale, appearance.scale, appearance.scale);
            ptr.getClass().adjustScale(ptr, scale, true);
            node.setScale(scale);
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
        bool updateMotion(const PlayerMotion& motion, float dt, bool dead = false,
            bool freshSnapshot = true, bool snapped = false)
        {
            if (dead)
            {
                if (!mDead)
                {
                    if (!mMotionGroup.empty()) mAnimation->disable(mMotionGroup);
                    if (!mLandingGroup.empty()) mAnimation->disable(mLandingGroup);
                    mLandingGroup.clear();
                    if (!mCombatVisual.group.empty()) mAnimation->disable(mCombatVisual.group);
                    mMotionGroup.clear();
                    mCombatVisual = {};
                    mRequestedMotion = MotionGroup::Count;
                    mAnimation->setHeadYaw(0.f);
                    mAnimation->setHeadPitch(0.f);
                    mAnimation->setUpperBodyYawRadians(0.f);
                    mAnimation->setLegsYawRadians(0.f);
                    mAnimation->setBodyPitchRadians(0.f);
                    for (const auto* group : {"death1", "death2", "death3", "death4", "death5"})
                        if (mAnimation->hasAnimation(group))
                        {
                            mAnimation->play(group, 3, MWRender::BlendMask_All, false, 1.f, "start", "stop", 0.f, 0);
                            mDeathGroup = group;
                            break;
                        }
                    mDead = true;
                }
                // Do not restart the one-shot death animation every network update.
                float before = 0.f, after = 0.f;
                const bool active = !mDeathGroup.empty() && mAnimation->getInfo(mDeathGroup, &before);
                mAnimation->runAnimation(std::min(interpolationFrameTime(dt), 0.2f));
                return active && mAnimation->getInfo(mDeathGroup, &after) && std::abs(after - before) > 0.00001f;
            }
            if (mDead)
            {
                if (!mDeathGroup.empty()) mAnimation->disable(mDeathGroup);
                mDeathGroup.clear();
                mDead = false;
                mRequestedMotion = MotionGroup::Count;
            }
            const auto index = static_cast<unsigned>(motion.group);
            if (index >= motionNames.size()) return false;
            if (mRequestedMotion == MotionGroup::Count) mMotionSpeed = motion.speed;
            if (snapped || motion.group == MotionGroup::Jump || !motion.combat.group.empty())
            {
                if (!mLandingGroup.empty()) mAnimation->disable(mLandingGroup);
                mLandingGroup.clear();
            }
            if (motion.group != mRequestedMotion)
            {
                const bool landing = !snapped && mRequestedMotion == MotionGroup::Jump
                    && motion.group == MotionGroup::Idle && mMotionGroup == "jump"
                    && motion.combat.group.empty();
                mRequestedMotion = motion.group;
                mMotionSpeed = motion.speed;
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
                        mAnimation->play(mMotionGroup, 1, MWRender::BlendMask_All, false, mMotionSpeed,
                                         "start", "stop", 0.f, std::numeric_limits<std::uint32_t>::max(),
                                         motion.group != MotionGroup::Jump);
                }
                if (landing)
                {
                    mAnimation->disable("jump");
                    mAnimation->play("jump", 3, MWRender::BlendMask_All, true, 1.f, "loop stop", "stop", 0.f, 0);
                    if (mAnimation->isPlaying("jump")) mLandingGroup = "jump";
                }
            }
            const float frameTime = interpolationFrameTime(dt);
            const float alpha = snapped ? 1.f : 1.f - std::exp(-12.f * frameTime);
            mMotionSpeed = std::lerp(mMotionSpeed, motion.speed, alpha);
            if (!mMotionGroup.empty())
                mAnimation->adjustSpeedMult(mMotionGroup, mMotionSpeed);
            const auto smooth = [alpha](float previous, float target) { return smoothNetworkAngle(previous, target, alpha); };
            mAnimation->setHeadYaw(smooth(mAnimation->getHeadYaw(), motion.headYaw));
            mAnimation->setHeadPitch(smooth(mAnimation->getHeadPitch(), motion.headPitch));
            mAnimation->setUpperBodyYawRadians(smooth(mAnimation->getUpperBodyYawRadians(), motion.upperBodyYaw));
            mAnimation->setLegsYawRadians(smooth(mAnimation->getLegsYawRadians(), motion.legsYaw));
            mAnimation->setBodyPitchRadians(smooth(mAnimation->getBodyPitchRadians(), motion.bodyPitch));
            // Reuse the bounded native combat segment format. This animation
            // instance is render-only, so text keys never execute gameplay.
            float localPhase = 0.f;
            const bool phaseBehind = freshSnapshot && !motion.combat.group.empty()
                && mAnimation->getInfo(motion.combat.group, &localPhase)
                && motion.combat.phase - localPhase > 0.25f;
            if (newCombatSegment(mCombatVisual, motion.combat) || phaseBehind)
            {
                if (!mCombatVisual.group.empty()) mAnimation->disable(mCombatVisual.group);
                if (!motion.combat.group.empty() && mAnimation->hasAnimation(motion.combat.group))
                    mAnimation->play(motion.combat.group, 2, MWRender::BlendMask_UpperBody,
                        false, motion.combat.speed, motion.combat.start, motion.combat.stop,
                        motion.combat.phase, 0);
            }
            else if (!motion.combat.group.empty())
                mAnimation->adjustSpeedMult(motion.combat.group, motion.combat.speed);
            mCombatVisual = motion.combat;
            float before = 0.f, after = 0.f;
            const bool active = !mMotionGroup.empty() && mAnimation->getInfo(mMotionGroup, &before);
            // The returned root movement is deliberately ignored; network transforms own translation.
            mAnimation->runAnimation(std::min(frameTime, 0.2f));
            if (!mLandingGroup.empty() && !mAnimation->isPlaying(mLandingGroup))
                mLandingGroup.clear();
            return active && mAnimation->getInfo(mMotionGroup, &after) && std::abs(after - before) > 0.00001f;
        }
    };
}
