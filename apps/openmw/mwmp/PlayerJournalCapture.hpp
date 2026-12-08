#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include "../mwbase/journal.hpp"
#include "NativeJournalBinding.hpp"
#include <algorithm>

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
        std::set<std::pair<std::string, std::string>> seen;
        const auto& entries = journal.getEntries();
        // Keep the most recent records; walk backwards to avoid scanning an unbounded history.
        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
        {
            if (result.history.size() >= maxJournalHistory)
            { result.historyComplete = false; break; }
            if (!it->mTopic.is<ESM::StringRefId>() || !it->mInfoId.is<ESM::StringRefId>())
            { result.historyComplete = false; continue; }
            auto quest = canonicalInventoryId(it->mTopic.getRefIdString());
            auto info = canonicalInventoryId(it->mInfoId.getRefIdString());
            const auto index = nativeJournalIndex(quest, info);
            if (!index || !seen.emplace(quest, info).second)
            { result.historyComplete = false; continue; }
            result.history.push_back({std::move(quest), std::move(info), *index});
        }
        std::reverse(result.history.begin(), result.history.end());
        return result;
    }
}
