#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <algorithm>
#include <optional>

namespace mwmp
{
    // Observe net positive item changes only across a single unambiguous new journal stage.
    // These are candidates, not proof of reward entitlement or executable grants.
    inline std::optional<QuestRewardObservation> observeQuestReward(const JournalValues& before,
        const JournalValues& after, const InventoryItems& oldItems, const InventoryItems& newItems)
    {
        if (!validInventory({1, oldItems}) || !validInventory({1, newItems}) || after.history.empty()) return std::nullopt;
        if (before.history.empty())
        {
            if (!before.historyComplete || !after.historyComplete || after.history.size() != 1) return std::nullopt;
        }
        else
        {
            if (after.history.size() < 2) return std::nullopt;
            // Exactly one new record, allowing only old prefix eviction at the bounded history limit.
            const auto overlap = after.history.size() - 1;
            if (overlap > before.history.size() || (overlap < before.history.size() && (after.historyComplete || before.history.size() != maxJournalHistory || after.history.size() != maxJournalHistory))
                || !std::equal(after.history.begin(), after.history.end() - 1, before.history.end() - overlap))
                return std::nullopt;
        }
        if ((!before.historyComplete && before.history.size() != maxJournalHistory)
            || (!after.historyComplete && after.history.size() != maxJournalHistory)) return std::nullopt;
        const auto& stage = after.history.back();
        if (std::any_of(before.history.begin(), before.history.end(), [&](const auto& entry) {
            return entry.quest == stage.quest && entry.info == stage.info;
        })) return std::nullopt;
        const auto oldQuest = before.quests.find(stage.quest), newQuest = after.quests.find(stage.quest);
        if (newQuest == after.quests.end() || newQuest->second.index != stage.index
            || (oldQuest == before.quests.end() && !before.complete)
            || (oldQuest != before.quests.end() && (oldQuest->second.finished || oldQuest->second.index >= stage.index)))
            return std::nullopt;
        QuestRewardObservation reward{stage, {}};
        for (const auto& [id, amount] : newItems)
        {
            const auto old = oldItems.find(id);
            const auto previous = old == oldItems.end() ? 0u : old->second;
            if (amount > previous) reward.gains.emplace(id, amount - previous);
        }
        if (!validRewardObservation(reward)) return std::nullopt;
        return reward;
    }

    struct QuestRewardLedger
    {
        std::vector<QuestRewardObservation> entries;
        bool complete = true;
        bool record(const QuestRewardObservation& reward)
        {
            if (!validRewardObservation(reward)) { complete = false; return false; }
            const auto existing = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
                return entry.stage.quest == reward.stage.quest && entry.stage.info == reward.stage.info;
            });
            if (existing != entries.end())
            {
                if (*existing != reward) complete = false;
                return false;
            }
            if (entries.size() >= maxRewardObservations) { complete = false; return false; }
            entries.push_back(reward);
            return true;
        }
        void attach(JournalValues& values) const
        {
            values.rewards.clear(); values.rewardHistoryComplete = complete;
            for (const auto& entry : entries)
            {
                const auto quest = values.quests.find(entry.stage.quest);
                if (quest == values.quests.end() || quest->second.index < entry.stage.index
                    || std::find(values.history.begin(), values.history.end(), entry.stage) == values.history.end())
                { values.rewardHistoryComplete = false; continue; }
                values.rewards.push_back(entry);
            }
        }
    };
}
