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
    inline void clearRewardObservations() { rewardLedger = {}; }
    inline void enableRewardCapture(bool enabled)
    {
        if (enabled != rewardCaptureEnabled) clearRewardObservations();
        rewardCaptureEnabled = enabled;
    }
    struct RewardCaptureSample
    {
        JournalValues journal;
        InventoryItems inventory;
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
            return RewardCaptureSample{captureJournal(*env.getJournal()), *items};
        }
        catch (...) { rewardLedger.complete = false; return std::nullopt; }
    }
    inline void finishRewardCapture(const std::optional<RewardCaptureSample>& before) noexcept
    {
        if (!before || !rewardCaptureEnabled) return;
        try
        {
            const auto after = sampleRewardState();
            if (!after) return;
            if (const auto reward = observeQuestReward(before->journal, after->journal, before->inventory, after->inventory))
                rewardLedger.record(*reward);
        }
        catch (...) { rewardLedger.complete = false; }
    }
}
