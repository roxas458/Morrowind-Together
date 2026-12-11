#pragma once
#include <components/openmw-mp/JournalBinding.hpp>

namespace mwmp
{
    enum class QuestTransition { Advance, Complete };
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
        if (from == local.quests.end() || to == remote.quests.end() || from->second.finished || to->second.finished != (transition == QuestTransition::Complete)
            || from->second.index <= 0 || next.index <= from->second.index || to->second.index != next.index
            || containsJournalRecord(local, next)) return std::nullopt;
        // Compare the entire recorded path for this quest, not just its last stage.
        std::vector<JournalRecord> localPath, remotePath;
        for (const auto& entry : local.history) if (entry.quest == id) localPath.push_back(entry);
        for (const auto& entry : remote.history) if (entry.quest == id) remotePath.push_back(entry);
        if (localPath.empty() || localPath.back().index != from->second.index
            || remotePath.size() != localPath.size() + 1 || remotePath.back() != next)
            return std::nullopt;
        remotePath.pop_back();
        if (remotePath != localPath) return std::nullopt;
        return next;
    }
}
