#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
#include <set>
#include <vector>
#include <utility>
#include <chrono>

namespace mwmp
{
    inline constexpr unsigned maxJournalQuests = 64, maxJournalTopics = 64, maxJournalHistory = 64;
    struct JournalRecord
    {
        std::string quest, info;
        std::int32_t index = 0;
        bool operator==(const JournalRecord&) const = default;
    };
    struct QuestProgress
    {
        std::int32_t index = 0;
        bool finished = false;
        bool operator==(const QuestProgress&) const = default;
    };
    inline constexpr unsigned maxRewardObservations = 16, maxRewardItems = 8;
    struct QuestRewardObservation
    {
        JournalRecord stage;
        InventoryItems gains;
        bool operator==(const QuestRewardObservation&) const = default;
    };
    struct JournalValues
    {
        std::map<std::string, QuestProgress> quests;
        std::set<std::string> topics;
        bool complete = true;
        // Oldest to newest in the retained chronological suffix.
        std::vector<JournalRecord> history;
        bool historyComplete = true;
        // Bounded session evidence only; never an inventory grant or authorization.
        std::vector<QuestRewardObservation> rewards;
        bool rewardHistoryComplete = true;
        bool operator==(const JournalValues&) const = default;
    };
    struct PlayerJournal
    {
        std::uint32_t revision = 0;
        JournalValues values;
    };
    inline constexpr auto journalHeartbeat = std::chrono::seconds(5);
    inline constexpr auto journalTimeout = std::chrono::seconds(15);
    inline bool journalFresh(std::chrono::steady_clock::time_point received, std::chrono::steady_clock::time_point now)
    { return received != std::chrono::steady_clock::time_point{} && now >= received && now - received < journalTimeout; }
    inline bool validJournalId(std::string_view id)
    {
        if (id.empty() || id.size() > 128 || id != canonicalInventoryId(id)) return false;
        for (unsigned char c : id) if (c < 32 || c == 127) return false;
        return true;
    }
    inline bool journalRevisionAcceptable(const PlayerJournal& old, const PlayerJournal& incoming)
    {
        return incoming.revision > old.revision || (incoming.revision == old.revision && incoming.values == old.values);
    }
    inline bool validRewardObservation(const QuestRewardObservation& reward)
    {
        if (!validJournalId(reward.stage.quest) || !validJournalId(reward.stage.info) || reward.stage.index <= 0
            || reward.gains.empty() || reward.gains.size() > maxRewardItems || !validInventory({1, reward.gains})) return false;
        for (const auto& [id, count] : reward.gains) if (!validJournalId(id)) return false;
        return true;
    }
    inline bool validJournal(const PlayerJournal& value)
    {
        if (!value.revision || value.values.quests.size() > maxJournalQuests
            || value.values.topics.size() > maxJournalTopics || value.values.history.size() > maxJournalHistory) return false;
        for (const auto& [id, state] : value.values.quests)
            if (!validJournalId(id)) return false;
        for (const auto& id : value.values.topics)
            if (!validJournalId(id)) return false;
        std::set<std::pair<std::string, std::string>> seen;
        for (const auto& entry : value.values.history)
            if (!validJournalId(entry.quest) || !validJournalId(entry.info) || entry.index == -1
                || !seen.emplace(entry.quest, entry.info).second) return false;
        if (value.values.rewards.size() > maxRewardObservations) return false;
        seen.clear();
        for (const auto& reward : value.values.rewards)
            if (!validRewardObservation(reward) || !seen.emplace(reward.stage.quest, reward.stage.info).second) return false;
        return true;
    }
}
