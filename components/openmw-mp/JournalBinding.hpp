#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <optional>

namespace mwmp
{
    enum class JournalMatch { Known, Missing, StageMismatch };
    template<class Lookup>
    JournalMatch bindJournalRecord(const JournalRecord& entry, Lookup&& lookup)
    {
        const auto stage = lookup(entry.quest, entry.info);
        if (!stage) return JournalMatch::Missing;
        return *stage == entry.index ? JournalMatch::Known : JournalMatch::StageMismatch;
    }
    inline bool containsJournalRecord(const JournalValues& journal, const JournalRecord& record)
    {
        for (const auto& local : journal.history)
            if (local == record) return true;
        return false;
    }
    // A missing entry in a partial local history is unknown, not proof it was never seen.
    enum class JournalDifference { Shared, RemoteOnly, Unknown };
    inline JournalDifference compareJournalRecord(const JournalValues& local, const JournalRecord& entry)
    {
        if (containsJournalRecord(local, entry)) return JournalDifference::Shared;
        return local.historyComplete ? JournalDifference::RemoteOnly : JournalDifference::Unknown;
    }
}
