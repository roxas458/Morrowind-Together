#pragma once
#include "PlayerJournalCapture.hpp"
#include <components/openmw-mp/QuestStageSync.hpp>
#include "../mwbase/statemanager.hpp"
#include "../mwworld/ptr.hpp"
#include <exception>

namespace mwmp
{
    // Determine the next distinct defined index, refusing ambiguous or inappropriate INFO records.
    inline std::optional<JournalRecord> nativeNextQuestStage(const std::string& quest, std::int32_t current,
        QuestTransition transition = QuestTransition::Advance)
    {
        if (!validJournalId(quest) || current < 0 || ((current == 0) != (transition == QuestTransition::Start)))
            return std::nullopt;
        const auto store = MWBase::Environment::get().getESMStore();
        const auto* dialogue = store->get<ESM::Dialogue>().search(ESM::RefId::stringRefId(quest));
        if (!dialogue || dialogue->mType != ESM::Dialogue::Journal) return std::nullopt;
        const ESM::DialInfo* next = nullptr;
        unsigned ties = 0;
        for (const auto& info : dialogue->mInfo)
        {
            const auto index = info.mData.mJournalIndex;
            if (index <= current) continue;
            if (!next || index < next->mData.mJournalIndex) { next = &info; ties = 1; }
            else if (index == next->mData.mJournalIndex) ++ties;
        }
        const auto expected = transition == QuestTransition::Complete ? ESM::DialInfo::QS_Finished : ESM::DialInfo::QS_None;
        if (!next || ties != 1 || next->mQuestStatus != expected
            || !next->mResultScript.empty() || !next->mSelects.empty()
            || !next->mId.is<ESM::StringRefId>() || next->mResponse.empty()) return std::nullopt;
        const auto info = canonicalInventoryId(next->mId.getRefIdString());
        if (!validJournalId(info)) return std::nullopt;
        return JournalRecord{quest, info, next->mData.mJournalIndex};
    }

    inline std::optional<JournalRecord> prepareNativeQuestStage(const MWBase::Journal& journal,
        const JournalValues& local, const JournalValues& remote, const std::string& id,
        QuestTransition transition = QuestTransition::Advance)
    {
        const auto nativeId = ESM::RefId::stringRefId(id);
        const auto quest = journal.getQuests().find(nativeId);
        const bool start = transition == QuestTransition::Start;
        if (start != (quest == journal.getQuests().end()) || (!start && quest->second.isFinished()))
            return std::nullopt;
        const auto next = nativeNextQuestStage(id, start ? 0 : quest->second.getIndex(), transition);
        if (!next || bindJournalRecord(*next, nativeJournalIndex) != JournalMatch::Known) return std::nullopt;
        // Internal quest records can include entries absent from the visible journal.
        const auto info = ESM::RefId::stringRefId(next->info);
        if (!start)
            for (const auto& entry : quest->second)
                if (entry.mInfoId == info) return std::nullopt;
        return planQuestStage(local, remote, id, *next, transition);
    }

    enum class QuestStageApply { Applied, Refused, Failed };
    inline QuestStageApply applyNativeQuestStage(MWBase::Journal& journal, const JournalValues& remote,
        const std::string& id, std::int32_t expectedCurrent, std::int32_t expectedNext,
        QuestTransition transition = QuestTransition::Advance)
    {
        if (MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
            return QuestStageApply::Refused;
        const auto local = captureJournal(journal);
        const auto from = local.quests.find(id);
        if (transition == QuestTransition::Start)
        {
            if (from != local.quests.end() || expectedCurrent != 0) return QuestStageApply::Refused;
        }
        else if (from == local.quests.end() || from->second.index != expectedCurrent) return QuestStageApply::Refused;
        const auto next = prepareNativeQuestStage(journal, local, remote, id, transition);
        if (!next || next->index != expectedNext) return QuestStageApply::Refused;
        const auto nativeId = ESM::RefId::stringRefId(id);
        try
        {
            // Native journal API inserts local-language text and sends the normal questUpdated Lua notification.
            // No remote script, reward, item transfer or dialogue result is executed by this code.
            journal.addEntry(nativeId, next->index, MWWorld::Ptr{});
            const auto* quest = journal.getQuestOrNull(nativeId);
            if (quest && quest->getIndex() == next->index
                && quest->isFinished() == (transition == QuestTransition::Complete)) return QuestStageApply::Applied;
        }
        catch (const std::exception&) { return QuestStageApply::Failed; }
        return QuestStageApply::Failed;
    }
}
