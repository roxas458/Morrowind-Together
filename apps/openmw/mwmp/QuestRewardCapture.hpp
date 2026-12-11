#pragma once
#include <components/openmw-mp/QuestRewardSync.hpp>
#include "PlayerInventoryCapture.hpp"
#include "PlayerJournalCapture.hpp"
#include "../mwbase/environment.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/world.hpp"

namespace mwmp
{
    // Main-thread only, session-local; never serialized in save games.
    inline QuestRewardLedger rewardLedger;
    inline bool rewardCaptureEnabled = false;
    inline std::uint64_t rewardCaptureGeneration = 0;
    inline void clearRewardObservations() { rewardLedger = {}; ++rewardCaptureGeneration; }
    inline void enableRewardCapture(bool enabled)
    {
        if (enabled != rewardCaptureEnabled) clearRewardObservations();
        rewardCaptureEnabled = enabled;
    }
    struct RewardCaptureSample
    {
        JournalValues journal;
        InventoryItems inventory;
        std::uint64_t generation;
    };
    inline std::optional<RewardCaptureSample> sampleRewardState() noexcept
    {
        if (!rewardCaptureEnabled) return std::nullopt;
        try
        {
            auto& env = MWBase::Environment::get();
            if (env.getStateManager()->getState() != MWBase::StateManager::State_Running) return std::nullopt;
            const auto items = captureInventory(env.getWorld()->getPlayerPtr());
            if (!items) { rewardLedger.complete = false; return std::nullopt; }
            return RewardCaptureSample{captureJournal(*env.getJournal()), *items, rewardCaptureGeneration};
        }
        catch (...) { rewardLedger.complete = false; return std::nullopt; }
    }
    inline void finishRewardCapture(const std::optional<RewardCaptureSample>& before) noexcept
    {
        if (!before || !rewardCaptureEnabled || before->generation != rewardCaptureGeneration) return;
        try
        {
            const auto after = sampleRewardState();
            if (!after || after->generation != before->generation) return;
            if (const auto reward = observeQuestReward(before->journal, after->journal, before->inventory, after->inventory))
                rewardLedger.record(*reward);
            else if (before->journal.history != after->journal.history
                && before->inventory != after->inventory)
                rewardLedger.complete = false; // ambiguous change, not proof of no reward
        }
        catch (...) { rewardLedger.complete = false; }
    }
}
