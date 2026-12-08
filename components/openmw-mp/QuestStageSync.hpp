#pragma once
#include <components/openmw-mp/JournalBinding.hpp>

namespace mwmp
{
    // One ordinary forward step only. No start, finish, restart or branch guessing.
    inline std::optional<JournalRecord> planQuestStage(const JournalValues& local,
        const JournalValues& remote, const std::string& id, const JournalRecord& next)
    {
        if (!validJournalId(id) || next.quest != id || !local.historyComplete || !remote.historyComplete)
            return std::nullopt;
        const auto from = local.quests.find(id), to = remote.quests.find(id);
        if (from == local.quests.end() || to == remote.quests.end() || from->second.finished || to->second.finished
            || from->second.index <= 0 || next.index <= from->second.index || to->second.index != next.index
            || containsJournalRecord(local, next)) return std::nullopt;
        const JournalRecord* localLast = nullptr;
        for (const auto& entry : local.history)
            if (entry.quest == id) localLast = &entry;
        if (!localLast || localLast->index != from->second.index) return std::nullopt;
        const JournalRecord* last = nullptr;
        const JournalRecord* previous = nullptr;
        for (const auto& entry : remote.history)
            if (entry.quest == id) { previous = last; last = &entry; }
        if (!last || !previous || *last != next || *previous != *localLast) return std::nullopt;
        return next;
    }
}
