#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <algorithm>
#include <optional>

namespace mwmp
{
    inline constexpr unsigned maxAuthorityQuests = 128;
    enum class QuestAuthorityStatus : std::uint8_t { Frozen, Active, Conflict };
    struct QuestAuthorityEntry
    {
        RemotePlayerId owner = 0;
        std::uint32_t journalRevision = 0;
        JournalRecord stage;
        bool finished = false;
        QuestAuthorityStatus status = QuestAuthorityStatus::Frozen;
        bool rewardObserved = false;
        bool operator==(const QuestAuthorityEntry&) const = default;
    };
    using QuestAuthorities = std::map<std::string, QuestAuthorityEntry>;
    struct QuestAuthoritySnapshot
    {
        std::uint64_t revision = 0;
        QuestAuthorities entries;
    };
    inline bool validQuestAuthority(const QuestAuthoritySnapshot& snapshot)
    {
        if (!snapshot.revision || snapshot.entries.size() > maxAuthorityQuests) return false;
        for (const auto& [id, e] : snapshot.entries)
            if (id != e.stage.quest || !validJournalId(id) || !validJournalId(e.stage.info) || e.stage.index <= 0
                || static_cast<unsigned>(e.status) > 2
                || (e.status == QuestAuthorityStatus::Active ? (!e.owner || !e.journalRevision)
                    : (e.journalRevision || e.rewardObserved))) return false;
        return true;
    }
    struct AuthorityPath
    {
        std::vector<JournalRecord> history;
        bool finished = false;
    };
    inline std::optional<AuthorityPath> questAuthorityPath(const JournalValues& values, const std::string& id)
    {
        if (!values.historyComplete) return std::nullopt;
        const auto quest = values.quests.find(id);
        if (quest == values.quests.end()) return std::nullopt;
        AuthorityPath path;
        for (const auto& record : values.history)
        {
            if (record.quest != id) continue;
            if (record.index <= 0 || (!path.history.empty() && record.index <= path.history.back().index)) return std::nullopt;
            path.history.push_back(record);
        }
        if (path.history.empty() || path.history.back().index != quest->second.index) return std::nullopt;
        path.finished = quest->second.finished;
        return path;
    }
    inline bool authorityPrefix(const AuthorityPath& a, const AuthorityPath& b)
    {
        if (a.history.size() > b.history.size() || !std::equal(a.history.begin(), a.history.end(), b.history.begin())) return false;
        if (a.history.size() == b.history.size()) return a.finished == b.finished;
        return !a.finished;
    }
    inline bool authorityMatches(const QuestAuthorityEntry& entry, RemotePlayerId owner,
        const PlayerJournal& journal, const JournalRecord& next, bool finished)
    {
        if (entry.status != QuestAuthorityStatus::Active || entry.owner != owner
            || entry.journalRevision != journal.revision || entry.stage != next || entry.finished != finished) return false;
        const auto path = questAuthorityPath(journal.values, next.quest);
        return path && path->history.back() == next && path->finished == finished;
    }
    // Each disk record contains only one committed shared path and its bounded
    // reward observations. No private dialogue topics, live GUIDs or journal revisions.
    using PersistentQuests = std::map<std::string, JournalValues>;
    inline bool validPersistentQuest(const std::string& id, const JournalValues& values)
    {
        if (!values.complete || !values.historyComplete || values.quests.size() != 1
            || !values.topics.empty() || !validJournal({1, values})) return false;
        const auto path = questAuthorityPath(values, id);
        if (!path || path->history != values.history) return false;
        for (const auto& reward : values.rewards)
            if (std::find(values.history.begin(), values.history.end(), reward.stage) == values.history.end()) return false;
        return true;
    }

    // Server-owned committed paths survive disconnect and optional disk restore.
    struct QuestAuthorityRegistry
    {
        struct Track
        {
            RemotePlayerId owner = 0;
            AuthorityPath committed;
            std::vector<QuestRewardObservation> rewards;
            // False means conflicting or truncated recorded evidence, not proof of no reward.
            bool evidenceConsistent = true;
        };
        std::map<std::string, Track> tracks;
        QuestAuthoritySnapshot snapshot{1, {}};
        bool storageChanged = false;
        PersistentQuests persistentQuests() const
        {
            PersistentQuests result;
            for (const auto& [id, track] : tracks)
            {
                JournalValues v;
                v.quests.emplace(id, QuestProgress{track.committed.history.back().index, track.committed.finished});
                v.history = track.committed.history;
                v.rewards = track.rewards;
                v.rewardHistoryComplete = track.evidenceConsistent;
                result.emplace(id, std::move(v));
            }
            return result;
        }
        bool restore(const PersistentQuests& values)
        {
            if (values.size() > maxAuthorityQuests) return false;
            QuestAuthorityRegistry restored;
            for (const auto& [id, v] : values)
            {
                if (!validPersistentQuest(id, v)) return false;
                const auto path = *questAuthorityPath(v, id);
                restored.tracks.emplace(id, Track{0, path, v.rewards, v.rewardHistoryComplete});
                QuestAuthorityEntry entry;
                entry.stage = path.history.back();
                entry.finished = path.finished;
                restored.snapshot.entries.emplace(id, std::move(entry));
            }
            *this = std::move(restored);
            return true;
        }
        bool refresh(const std::map<RemotePlayerId, const PlayerJournal*>& journals)
        {
            storageChanged = false;
            using Reports = std::map<RemotePlayerId, AuthorityPath>;
            std::map<std::string, Reports> reports;
            for (const auto& [owner, journal] : journals)
                if (owner && journal && validJournal(*journal))
                    for (const auto& [id, state] : journal->values.quests)
                        if (auto path = questAuthorityPath(journal->values, id))
                            reports[id].emplace(owner, std::move(*path));
            QuestAuthorities disputedInitial;
            for (const auto& [id, candidates] : reports)
            {
                if (tracks.contains(id) || tracks.size() >= maxAuthorityQuests) continue;
                // A short common prefix does not prove that longer branches agree.
                // Compare every report against the longest path before committing it.
                const auto longest = std::max_element(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
                    return a.second.history.size() < b.second.history.size();
                });
                const auto& initial = longest->second;
                const bool disputed = std::any_of(candidates.begin(), candidates.end(), [&](const auto& candidate) {
                    return !authorityPrefix(candidate.second, initial);
                });
                if (!disputed)
                {
                    tracks.emplace(id, Track{longest->first, initial});
                    storageChanged = true;
                }
                else if (disputedInitial.size() < maxAuthorityQuests)
                {
                    QuestAuthorityEntry entry;
                    entry.stage = initial.history.back();
                    entry.finished = initial.finished;
                    entry.status = QuestAuthorityStatus::Conflict;
                    disputedInitial.emplace(id, std::move(entry));
                }
            }
            QuestAuthorities next;
            bool evidenceChanged = false;
            for (auto& [id, track] : tracks)
            {
                const auto& candidates = reports[id];
                auto source = candidates.find(track.owner);
                // Only an exact matching path may replace a departed owner.
                if (!journals.contains(track.owner))
                    for (auto it = candidates.begin(); it != candidates.end(); ++it)
                        if (authorityPrefix(track.committed, it->second) && authorityPrefix(it->second, track.committed))
                        { track.owner = it->first; source = it; break; }
                bool conflict = false;
                for (const auto& [owner, path] : candidates)
                    if (!authorityPrefix(path, track.committed) && !authorityPrefix(track.committed, path)) conflict = true;
                if (source != candidates.end() && !authorityPrefix(track.committed, source->second))
                    conflict = true; // reject owner rollback as well as a changed branch
                if (!conflict && source != candidates.end())
                {
                    for (const auto& [owner, path] : candidates)
                        if (!authorityPrefix(path, source->second) && !authorityPrefix(source->second, path)) conflict = true;
                    if (!conflict && (track.committed.history != source->second.history
                        || track.committed.finished != source->second.finished))
                    {
                        track.committed = source->second;
                        storageChanged = true;
                    }
                }
                QuestAuthorityEntry entry;
                entry.owner = track.owner; entry.stage = track.committed.history.back(); entry.finished = track.committed.finished;
                entry.status = conflict ? QuestAuthorityStatus::Conflict : QuestAuthorityStatus::Frozen;
                if (!conflict && source != candidates.end())
                {
                    const auto& journal = *journals.at(track.owner);
                    entry.status = QuestAuthorityStatus::Active;
                    entry.journalRevision = journal.revision;
                    entry.rewardObserved = journal.values.rewardHistoryComplete && std::any_of(journal.values.rewards.begin(), journal.values.rewards.end(),
                        [&](const auto& reward) { return reward.stage == entry.stage; });
                    if (journal.values.rewardHistoryComplete)
                        for (const auto& reward : journal.values.rewards)
                        {
                            if (std::find(track.committed.history.begin(), track.committed.history.end(), reward.stage)
                                == track.committed.history.end()) continue;
                            const auto old = std::find_if(track.rewards.begin(), track.rewards.end(),
                                [&](const auto& v) { return v.stage == reward.stage; });
                            if (old != track.rewards.end() && *old == reward) continue;
                            if (old != track.rewards.end() || track.rewards.size() >= maxRewardObservations)
                            {
                                if (track.evidenceConsistent) { track.evidenceConsistent = false; evidenceChanged = true; }
                                continue;
                            }
                            track.rewards.push_back(reward); evidenceChanged = true;
                        }
                }
                // A different observation for a committed stage is ambiguous evidence,
                // even if it comes from a non-owner. Never infer a reward grant.
                for (const auto& [reporter, path] : candidates)
                {
                    const auto& journal = *journals.at(reporter);
                    if (!journal.values.rewardHistoryComplete) continue;
                    for (const auto& observed : journal.values.rewards)
                    {
                        if (std::find(path.history.begin(), path.history.end(), observed.stage) == path.history.end())
                            continue;
                        const auto old = std::find_if(track.rewards.begin(), track.rewards.end(),
                            [&](const auto& known) { return known.stage == observed.stage; });
                        if (old != track.rewards.end() && *old != observed && track.evidenceConsistent)
                        {
                            track.evidenceConsistent = false;
                            evidenceChanged = true;
                        }
                    }
                }
                if (!track.evidenceConsistent) entry.rewardObserved = false;
                next.emplace(id, std::move(entry));
            }
            for (auto& [id, entry] : disputedInitial)
                if (next.size() < maxAuthorityQuests) next.emplace(id, std::move(entry));
            storageChanged |= evidenceChanged;
            if (next == snapshot.entries && !evidenceChanged) return false;
            snapshot.entries = std::move(next); ++snapshot.revision;
            return true;
        }
    };
}
