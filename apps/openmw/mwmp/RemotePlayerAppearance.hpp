#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadbody.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadclot.hpp>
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
    inline PlayerAppearance captureAppearance(const MWWorld::Ptr& player)
    {
        PlayerAppearance result;
        if (player.isEmpty() || player.getType() != ESM::NPC::sRecordId) return result;
        const auto& base = *player.get<ESM::NPC>()->mBase;
        result.race = base.mRace.toString();
        result.head = base.mHead.toString();
        result.hair = base.mHair.toString();
        result.male = base.isMale();
        static_assert(MWWorld::InventoryStore::Slots == 19);
        const auto& inv = player.getClass().getInventoryStore(player);
        for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
        {
            const auto iter = inv.getSlot(slot);
            if (iter != inv.end() && (iter->getType() == ESM::Armor::sRecordId || iter->getType() == ESM::Clothing::sRecordId))
                result.equipment[slot] = iter->getCellRef().getRefId().toString();
        }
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
            : mBase(resolve(appearance)), mRef(ESM::makeBlankCellRef(), &mBase)
        {
            const MWWorld::Ptr ptr(&mRef, nullptr);
            MWClass::Npc::initializeAppearancePreview(ptr);
            auto& inv = ptr.getClass().getInventoryStore(ptr);
            const auto& store = *MWBase::Environment::get().getESMStore();
            for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
            {
                if (appearance.equipment[slot].empty()) continue;
                try
                {
                    const auto id = ESM::RefId::stringRefId(appearance.equipment[slot]);
                    const auto type = store.find(id);
                    if (type != ESM::Armor::sRecordId && type != ESM::Clothing::sRecordId) continue;
                    MWWorld::ManualRef item(store, id);
                    inv.equipAppearancePreview(slot, item.getPtr());
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "MT remote cosmetic item skipped: " << e.what();
                }
            }
            mAnimation = new MWRender::NpcAnimation(ptr, &node, &resources, true);
            if (!mAnimation->getObjectRoot() || mAnimation->getObjectRoot()->getNumChildren() == 0)
                throw std::runtime_error("Remote NPC has no model");
            mAnimation->setRemoteRenderOnly(true);
            mAnimation->setAccumulation(osg::Vec3f(1.f, 1.f, 1.f));
            mAnimation->runAnimation(0.f);
            const auto& race = store.get<ESM::Race>().find(mBase.mRace)->mData;
            const float height = appearance.male ? race.mMaleHeight : race.mFemaleHeight;
            const float weight = appearance.male ? race.mMaleWeight : race.mFemaleWeight;
            node.setScale(osg::Vec3d(weight, weight, height));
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
