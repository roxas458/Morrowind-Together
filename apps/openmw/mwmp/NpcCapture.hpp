#pragma once
#include "PlayerCellCapture.hpp"
#include "PlayerMotionCapture.hpp"
#include <components/openmw-mp/NpcSnapshot.hpp>
#include "../mwbase/world.hpp"
#include "../mwworld/refdata.hpp"
#include <set>

namespace mwmp
{
    // Capture only the player's loaded ESM3 cell. Do not create or move actors.
    inline std::vector<NpcState> captureNpcs(MWBase::World& world, const MWWorld::Ptr& player)
    {
        std::vector<NpcState> actors;
        if (player.isEmpty() || !player.isInCell()) return actors;
        std::set<std::pair<std::int32_t, std::uint32_t>> ids;
        player.getCell()->forEach([&](const MWWorld::Ptr& ptr) {
            if (ptr == player || (ptr.getType() != ESM::REC_NPC_ && ptr.getType() != ESM::REC_CREA)
                || !ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0) return true;
            const auto ref = ptr.getCellRef().getRefNum();
            const auto id = ptr.getCellRef().getRefId();
            if (!ref.hasContentFile() || !ref.mIndex || !id.is<ESM::StringRefId>()) return true;
            const auto base = id.getRefIdString();
            if (base.empty() || base.size() > 128 || ref.mContentFile >= 1000
                || !ids.emplace(ref.mContentFile, ref.mIndex).second) return true;
            const auto& pos = ptr.getRefData().getPosition();
            const auto motion = captureMotion(world.getAnimation(ptr));
            NpcState actor{ref.mContentFile, ref.mIndex, std::string(base),
                {pos.pos[0], pos.pos[1], pos.pos[2]}, {pos.rot[0], pos.rot[1], pos.rot[2]},
                motion.group, motion.speed};
            for (float f : actor.position) if (!std::isfinite(f) || std::abs(f) > 1e8f) return true;
            for (float f : actor.rotation) if (!std::isfinite(f) || std::abs(f) > 1000.f) return true;
            actors.push_back(std::move(actor));
            return actors.size() < maxNpcStates;
        });
        return actors;
    }
}
