#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include "../mwbase/journal.hpp"

namespace mwmp
{
    // Observe journal state only; do not invoke quest scripts or share player-specific text.
    inline JournalValues captureJournal(const MWBase::Journal& journal)
    {
        JournalValues result;
        for (const auto& [id, quest] : journal.getQuests())
        {
            if (!id.is<ESM::StringRefId>() || result.quests.size() >= maxJournalQuests)
            { result.complete = false; continue; }
            const auto key = canonicalInventoryId(id.getRefIdString());
            if (!validJournalId(key) || !result.quests.emplace(key,
                QuestProgress{quest.getIndex(), quest.isFinished()}).second)
                result.complete = false;
        }
        for (const auto& [id, topic] : journal.getTopics())
        {
            if (!id.is<ESM::StringRefId>() || result.topics.size() >= maxJournalTopics)
            { result.complete = false; continue; }
            const auto key = canonicalInventoryId(id.getRefIdString());
            if (!validJournalId(key) || !result.topics.emplace(key).second) result.complete = false;
        }
        return result;
    }
}
