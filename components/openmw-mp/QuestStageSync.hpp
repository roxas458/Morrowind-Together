#pragma once
#include <components/openmw-mp/JournalBinding.hpp>

namespace mwmp
{
    enum class QuestTransition { Advance, Complete, Start };
    // One forward step only. A completion requires a separately validated native final INFO.
    inline std::optional<JournalRecord> planQuestStage(const JournalValues& local,
        const JournalValues& remote, const std::string& id, const JournalRecord& next,
        QuestTransition transition = QuestTransition::Advance)
    {
        if (!validJournalId(id) || !validJournalId(next.info) || next.quest != id
            || !local.historyComplete || !remote.historyComplete
            || !validJournal({1, local}) || !validJournal({1, remote}))
            return std::nullopt;
        const auto from = local.quests.find(id), to = remote.quests.find(id);
        if (to == remote.quests.end() || to->second.finished != (transition == QuestTransition::Complete)
            || next.index <= 0 || to->second.index != next.index || containsJournalRecord(local, next))
            return std::nullopt;
        // Compare the entire recorded path for this quest, not just its last stage.
        std::vector<JournalRecord> localPath, remotePath;
        for (const auto& entry : local.history) if (entry.quest == id) localPath.push_back(entry);
        for (const auto& entry : remote.history) if (entry.quest == id) remotePath.push_back(entry);
        if (transition == QuestTransition::Start)
        {
            if (!local.complete || !remote.complete || from != local.quests.end() || !localPath.empty()
                || remotePath.size() != 1 || remotePath.front() != next) return std::nullopt;
            return next;
        }
        if (from == local.quests.end() || from->second.finished || from->second.index <= 0
            || next.index <= from->second.index || localPath.empty() || localPath.back().index != from->second.index
            || remotePath.size() != localPath.size() + 1 || remotePath.back() != next)
            return std::nullopt;
        remotePath.pop_back();
        if (remotePath != localPath) return std::nullopt;
        return next;
    }

    // Applies only to a locally opted-in journal. Automatic changes never
    // finish a quest, replay a reward, or fill a gap in either history.
    inline std::optional<QuestTransition> followQuestTransition(const JournalValues& local,
        const JournalValues& remote, const JournalRecord& next)
    {
        if (!local.complete || !remote.complete || !local.rewardHistoryComplete || !remote.rewardHistoryComplete
            || local.history.size() >= maxJournalHistory || (!local.quests.contains(next.quest)
                && local.quests.size() >= maxJournalQuests)) return std::nullopt;
        for (const auto* journal : {&local, &remote})
            for (const auto& reward : journal->rewards)
                if (reward.stage.quest == next.quest && reward.stage.index >= next.index) return std::nullopt;
        const auto transition = local.quests.contains(next.quest) ? QuestTransition::Advance : QuestTransition::Start;
        if (!planQuestStage(local, remote, next.quest, next, transition)) return std::nullopt;
        return transition;
    }
}
