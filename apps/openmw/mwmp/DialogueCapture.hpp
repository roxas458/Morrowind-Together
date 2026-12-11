#pragma once
#include <components/openmw-mp/DialogueSession.hpp>
#include <components/openmw-mp/NpcSnapshot.hpp>
#include "PlayerCellCapture.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/class.hpp"
#include "../mwmechanics/creaturestats.hpp"

namespace mwmp
{
    // Observe the actual native dialogue window's reference; never open a remote conversation.
    inline DialogueValues captureDialogue(const MWWorld::Ptr& actor, const PlayerCell& playerCell, std::string_view topic = {}, const DialogueChoiceState& choices = {})
    {
        if (actor.isEmpty() || !actor.isInCell() || !actor.getClass().isActor()
            || actor.getCellRef().getCount() <= 0 || !actor.getRefData().isEnabled()
            || actor.getClass().getCreatureStats(actor).isDead()) return {};
        const auto ref = actor.getCellRef().getRefNum();
        const auto base = actor.getCellRef().getRefId();
        if (!ref.hasContentFile() || !base.is<ESM::StringRefId>()) return {};
        DialogueValues value{true, captureCell(*actor.getCell()->getCell()), ref.mContentFile,
            ref.mIndex, canonicalInventoryId(base.getRefIdString())};
        const auto canonicalTopic = canonicalInventoryId(topic);
        if (validJournalId(canonicalTopic)) value.topicId = canonicalTopic;
        value.choices = choices;
        return validDialogueSession({1, value}) && npcCellInScope(playerCell, value.cell) ? value : DialogueValues{};
    }
}
