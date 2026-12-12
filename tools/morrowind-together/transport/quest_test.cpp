#include <components/openmw-mp/QuestStageSync.hpp>
#include <components/openmw-mp/QuestAuthority.hpp>
#include <components/openmw-mp/DialogueSession.hpp>
#include <iostream>
#include <source_location>
#include <stdexcept>

namespace
{
    void check(bool result, const std::source_location at = std::source_location::current())
    {
        if (!result) throw std::runtime_error("journal regression line " + std::to_string(at.line()));
    }
}

int main()
{
    using namespace mwmp;
    const std::string id = "mod quest";
    const JournalRecord first{id, "mod_a", 10}, second{id, "mod_b", 30};
    JournalValues empty, a;
    a.quests[id] = {10, false};
    a.history.push_back(first);
    auto b = a;
    b.quests[id].index = 30;
    b.history.push_back(second);
    check(followQuestTransition(empty, a, first) == QuestTransition::Start);
    check(!planQuestStage(empty, a, id, first)); // Manual advance cannot implicitly start a quest.
    check(!followQuestTransition(empty, b, second));
    check(followQuestTransition(a, b, second) == QuestTransition::Advance);
    check(!followQuestTransition(b, b, second));
    check(!followQuestTransition(b, a, first));
    auto invalid = b;
    invalid.history.front().info = "alternate";
    check(!followQuestTransition(a, invalid, second));
    invalid = b;
    invalid.quests[id].finished = true;
    check(!followQuestTransition(a, invalid, second));
    check(planQuestStage(a, invalid, id, second, QuestTransition::Complete) == second);
    invalid = b;
    invalid.rewards.push_back({second, {{"mod item", 1}}});
    check(!followQuestTransition(a, invalid, second));
    invalid = b;
    invalid.rewardHistoryComplete = false;
    check(!followQuestTransition(a, invalid, second));
    invalid = empty;
    invalid.complete = false;
    check(!followQuestTransition(invalid, a, first));
    invalid = a;
    invalid.historyComplete = false;
    check(!followQuestTransition(invalid, b, second));
    invalid = a;
    invalid.quests.clear();
    check(!followQuestTransition(invalid, a, first));
    QuestAuthorityEntry grant{33, 7, second, false, QuestAuthorityStatus::Active};
    check(authorityMatches(grant, 33, {7, b}, second, false));
    check(!authorityMatches(grant, 33, {8, b}, second, false));
    grant.status = QuestAuthorityStatus::Conflict;
    check(!authorityMatches(grant, 33, {7, b}, second, false));

    DialogueValues actor{true, PlayerCell::interior("inn"), 7, 23, "actor"};
    auto moved = actor;
    moved.cell = PlayerCell::interior("hall");
    check(sameDialogueReference(actor, moved) && !sameDialogueActor(actor, moved));
    moved.contentFile = 8;
    check(!sameDialogueReference(actor, moved));
    check(!sameDialogueReference({}, {}));
    const auto sent = std::chrono::steady_clock::time_point{} + dialogueHeartbeat;
    check(dialogueFresh(sent, sent + dialogueHeartbeat));
    check(!dialogueFresh(sent, sent + dialogueTimeout));
    std::cout << "MT_QUEST_FOLLOW_AND_DIALOGUE_OK\n";
}
