#pragma once
#include "ClientSession.hpp"
#include "PlayerJournalCapture.hpp"
#include "NativeQuestFollow.hpp"
#include "WorldCapture.hpp"
#include <components/openmw-mp/WorldTimeSync.hpp>
#include "../mwgui/windowmanagerimp.hpp"
#include <charconv>
#include <algorithm>
#include <string_view>

namespace mwmp
{
    inline bool handleInteractionCommand(std::string_view command, ClientSession& session, MWGui::WindowManager& ui,
        NativeQuestFollow& follow)
    {
        if (command != "/mt" && !command.starts_with("/mt ")) return false;
        const auto print = [&](const std::string& text) {
            ui.printToConsole("[MT] " + text + "\n", MWBase::WindowManager::sConsoleColor_Info);
        };
        if (command == "/mt" || command == "/mt status")
        {
            print("Morrowind Together | " + std::string(sessionUiText(session.uiState())));
            print("Players: " + std::to_string(session.roster().size())
                + " | session: " + std::to_string(session.sessionGeneration()));
            if (session.serverPort()) print("Server: " + session.serverAddress() + ":" + std::to_string(session.serverPort()));
            if (session.uiState() == SessionUiState::Ready)
                print(session.worldWasRecovered() ? "Persistent world restored by server." : "No persistent world restored.");
            print("Commands: /mt players | /mt say <message> | /mt help");
        }
        else if (command == "/mt help")
        {
            print("Session: /mt status | /mt players | /mt reconnect | /mt disconnect");
            print("Chat: /mt say <message> | /mt mute <slot> | /mt unmute <slot>");
            print("World: /mt world | /mt weather | /mt globals | /mt cells | /mt recovery");
            print("Entities: /mt npcs | /mt npcstatus | /mt objects | /mt objectstatus | /mt netstats");
            print("Quests: /mt quests | /mt journal | /mt topics | /mt queststages | /mt questcompletions");
            print("Follow journal entries with /mt questfollow <id> or stop with /mt questunfollow [id]");
            print("Quest actions: /mt questapply | /mt questfinish | /mt questrewards | /mt questauthority");
            print("Dialogue: /mt dialogues | /mt dialoguetopics | /mt dialoguechoices");
        }
        else if (command == "/mt disconnect")
        {
            session.disconnect();
            print(session.canReconnect() ? "Disconnected. /mt reconnect to join again." : "Disconnected; no previous destination.");
        }
        else if (command == "/mt reconnect")
        {
            if (session.isConnected()) print("Already connected; disconnect first.");
            else
            {
                const int result = session.reconnect();
                if (result == 0) print("Handshake sent. Waiting for player presence.");
                else print("Reconnect failed (" + std::to_string(result) + "): " + std::string(connectionErrorText(result)));
            }
        }
        else if (command == "/mt netstats")
        {
            print("Player snapshots skipped: " + std::to_string(session.playerSnapshotsSuppressed())
                + ", NPC snapshots skipped: " + std::to_string(session.npcSuppressedCount())
                + ", object snapshots skipped: " + std::to_string(session.objectSuppressedCount()));
        }
        else if (command == "/mt npcstatus")
        {
            const auto& status = session.npcBindingSummary();
            print("Local NPC bindings: " + std::to_string(status.matched)
                + ", missing: " + std::to_string(status.missing)
                + ", wrong base: " + std::to_string(status.mismatched)
                + ", ambiguous: " + std::to_string(status.ambiguous)
                + ", transforms applied: " + std::to_string(session.npcAppliedCount())
                + ", expired batches: " + std::to_string(session.npcExpiredCount())
                + ", unchanged sends skipped: " + std::to_string(session.npcSuppressedCount()));
        }
        else if (command == "/mt npcs")
        {
            for (const auto& [owner, batch] : session.npcSnapshots())
                print("Cell " + batch.cell.id + (batch.cell.kind == CellKind::Exterior
                    ? " [" + std::to_string(batch.cell.x) + "," + std::to_string(batch.cell.y) + "]" : "")
                    + ": " + std::to_string(batch.actors.size()) + " NPC records");
            if (session.npcSnapshots().empty()) print("No NPC snapshots received.");
        }
        else if (command == "/mt objectstatus")
        {
            const auto& status = session.objectBindingSummary();
            print("Local object bindings: " + std::to_string(status.matched)
                + ", missing: " + std::to_string(status.missing)
                + ", wrong base/type: " + std::to_string(status.mismatched)
                + ", ambiguous: " + std::to_string(status.ambiguous)
                + ", different state: " + std::to_string(status.different)
                + ", doors updated: " + std::to_string(session.doorsChanged())
                + ", containers updated: " + std::to_string(session.containersChanged())
                + ", object transforms updated: " + std::to_string(session.objectTransformsChanged()));
            print("Authority releases observed: " + std::to_string(session.objectAuthorityReleases())
                + ", expired batches: " + std::to_string(session.objectExpiredCount())
                + ", unchanged sends skipped: " + std::to_string(session.objectSuppressedCount()));
            const auto lifecycle = session.objectLifecycleCounts();
            print("Replicas: " + std::to_string(lifecycle[0]) + ", spawned: " + std::to_string(lifecycle[1])
                + ", despawned: " + std::to_string(lifecycle[2]) + ", conflicts: " + std::to_string(lifecycle[3]));
        }
        else if (command == "/mt questfollow" || command.starts_with("/mt questfollow ")
            || command == "/mt questunfollow" || command.starts_with("/mt questunfollow "))
        {
            const bool stop = command.starts_with("/mt questunfollow");
            const auto arg = command.find(' ', 4);
            auto& chosen = follow.ids(session);
            if (arg == std::string_view::npos)
            {
                if (stop) chosen.clear();
                if (chosen.empty()) print("No quests followed.");
                for (const auto& id : chosen) print("Following " + id);
                return true;
            }
            const auto id = canonicalInventoryId(command.substr(arg + 1));
            if (!validJournalId(id)) { print("Use an ID listed by /mt quests."); return true; }
            if (stop)
            {
                chosen.erase(id);
                print("Stopped following " + id);
                return true;
            }
            if (!session.worldReplayReady() || !rewardCaptureEnabled
                || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
            { print("Load a character and wait for world synchronization."); return true; }
            const auto store = MWBase::Environment::get().getESMStore();
            const auto* record = store->get<ESM::Dialogue>().search(ESM::RefId::stringRefId(id));
            if (!record || record->mType != ESM::Dialogue::Journal || chosen.size() >= maxJournalQuests)
            { print("Unknown journal ID or too many followed quests."); return true; }
            chosen.insert(id);
            print("Following " + id + " for this character and session. Simple journal entries only."
                " Finish manually. No item or script replay.");
        }
        else if (command == "/mt quests")
        {
            for (const auto& [owner, journal] : session.remoteJournals())
            {
                const auto person = session.roster().find(owner);
                const auto name = person == session.roster().end() ? std::string("Remote player") : person->second.name;
                print(name + ": " + std::to_string(journal.values.quests.size()) + " quests"
                    + (journal.values.complete ? "" : " (partial journal)"));
                for (const auto& [id, state] : journal.values.quests)
                    print(id + ": " + std::to_string(state.index) + (state.finished ? " (finished)" : ""));
            }
            if (session.remoteJournals().empty()) print("No remote journals received.");
        }
        else if (command == "/mt queststages" || command == "/mt questcompletions")
        {
            if (!session.isConnected() || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
            { print("Join a session with a loaded game first."); return true; }
            const bool finishing = command == "/mt questcompletions";
            const auto transition = finishing ? QuestTransition::Complete : QuestTransition::Advance;
            const auto journal = MWBase::Environment::get().getJournal();
            const auto local = captureJournal(*journal);
            unsigned proposals = 0;
            for (const auto& [owner, snapshot] : session.remoteJournals())
            {
                const auto person = session.roster().find(owner);
                if (person == session.roster().end()) continue;
                for (const auto& [id, progress] : snapshot.values.quests)
                {
                    const auto next = prepareNativeQuestStage(*journal, local, snapshot.values, id, transition);
                    if (!next || !session.authorizesQuestStage(owner, snapshot, *next, finishing)) continue;
                    ++proposals;
                    print(std::string(finishing ? "/mt questfinish " : "/mt questapply ") + std::to_string(person->second.slot) + " "
                        + std::to_string(snapshot.revision) + " " + std::to_string(local.quests.at(id).index)
                        + " " + std::to_string(next->index) + " " + id);
                }
            }
            if (!proposals) print(finishing ? "No eligible final journal entries. Both quest histories must match before the final stage."
                : "No eligible one-stage advances. Both quest histories must match before the next stage.");
            else print("Experimental: back up your save before applying a listed command. This does not synchronize quest world effects.");
        }
        else if (command.starts_with("/mt questapply ") || command.starts_with("/mt questfinish "))
        {
            if (!session.isConnected() || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
            { print("Join a session with a loaded game first."); return true; }
            const bool finishing = command.starts_with("/mt questfinish ");
            const auto transition = finishing ? QuestTransition::Complete : QuestTransition::Advance;
            const std::string_view prefix = finishing ? "/mt questfinish " : "/mt questapply ";
            auto args = command.substr(prefix.size());
            const auto take = [&]() {
                const auto end = args.find(' ');
                const auto token = args.substr(0, end);
                args = end == std::string_view::npos ? std::string_view{} : args.substr(end + 1);
                return token;
            };
            const auto number = [&](auto& value) {
                const auto token = take();
                if (token.empty()) return false;
                const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
                return error == std::errc{} && end == token.data() + token.size();
            };
            std::uint16_t slot{}; std::uint32_t revision{}; std::int32_t from{}, to{};
            if (!number(slot) || !number(revision) || !number(from) || !number(to) || !revision || !validJournalId(args))
            { print(finishing ? "Use /mt questcompletions for an exact /mt questfinish command."
                : "Use /mt queststages for an exact /mt questapply command."); return true; }
            const auto id = std::string(args);
            for (const auto& [owner, snapshot] : session.remoteJournals())
            {
                const auto person = session.roster().find(owner);
                if (person == session.roster().end() || person->second.slot != slot) continue;
                if (snapshot.revision != revision) { print("Remote journal changed; refresh the proposal list."); return true; }
                const auto journal = MWBase::Environment::get().getJournal();
                const auto next = prepareNativeQuestStage(*journal, captureJournal(*journal), snapshot.values, id, transition);
                if (!next || next->index != to || !session.authorizesQuestStage(owner, snapshot, *next, finishing))
                { print("Server authority unavailable, stale or conflicted; refresh the proposal list."); return true; }
                const auto result = applyNativeQuestStage(*MWBase::Environment::get().getJournal(), snapshot.values, id, from, to, transition);
                print(result == QuestStageApply::Applied ? (finishing ? "Quest completed in local journal." : "Quest journal stage advanced.")
                    : result == QuestStageApply::Refused ? "Transition refused; refresh the proposal list."
                    : "Stage application failed; inspect your journal and restore the backup if needed.");
                return true;
            }
            print("Remote player journal unavailable.");
        }
        else if (command == "/mt journal")
        {
            if (MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
            { print("Load a game first."); return true; }
            const auto native = MWBase::Environment::get().getJournal();
            const auto local = captureJournal(*native);
            for (const auto& [owner, journal] : session.remoteJournals())
            {
                const auto person = session.roster().find(owner);
                const auto name = person == session.roster().end() ? std::string("Remote player") : person->second.name;
                print(name + ": " + std::to_string(journal.values.history.size()) + " journal records"
                    + (journal.values.historyComplete ? "" : " (partial history)"));
                for (const auto& entry : journal.values.history)
                {
                    const auto match = bindJournalRecord(entry, nativeJournalIndex);
                    const auto difference = compareJournalRecord(local, entry);
                    const char* status = match == JournalMatch::Missing ? "unknown record"
                        : match == JournalMatch::StageMismatch ? "stage mismatch"
                        : difference == JournalDifference::Shared ? "shared"
                        : difference == JournalDifference::RemoteOnly ? "remote only" : "local history partial";
                    print(entry.quest + " / " + entry.info + ": " + std::to_string(entry.index) + " [" + status + "]");
                }
            }
            if (session.remoteJournals().empty()) print("No remote journals received.");
        }
        else if (command == "/mt recovery")
        {
            if (!session.worldReplayReady()) print("Waiting for verified world replay.");
            else
            {
                print(session.worldWasRecovered() ? "Server restored a persistent world." : "Server started without a restored world.");
                print("World revision " + std::to_string(session.sharedWorld().revision)
                    + " / globals revision " + std::to_string(session.sharedGlobals().revision)
                    + " / regions " + std::to_string(session.regionalWeather().size())
                    + " / cells " + std::to_string(session.cellProgress().size()));
                print("Recovered static object archives require compatible complete observations before a new lease; no automatic object restoration.");
            }
        }
        else if (command == "/mt cells")
        {
            const auto& cells = session.cellProgress();
            print("Recorded cells: " + std::to_string(cells.size()) + " / " + std::to_string(maxProgressCells));
            for (const auto& [cell, progress] : cells)
            {
                const std::string location = cell.kind == CellKind::Exterior
                    ? cell.id + " (" + std::to_string(cell.x) + ", " + std::to_string(cell.y) + ")" : cell.id;
                print(location + " / visits " + std::to_string(progress.visits)
                    + " / revision " + std::to_string(progress.revision)
                    + (progress.archive ? " / objects " + std::to_string(progress.archive->objects.size())
                        + (progress.archive->complete ? " (complete observation)" : " (partial observation)") : " / no archive"));
            }
            print("Historical state only; no automatic object restoration.");
        }
        else if (command == "/mt globals")
        {
            const auto& globals = session.sharedGlobals();
            if (!globals.revision) print("No shared globals received. Opt-in content records are required.");
            else
            {
                print("Shared globals revision " + std::to_string(globals.revision)
                    + (globals.owner ? (session.isLocalPlayer(globals.owner) ? " / local owner" : " / remote owner") : " / frozen"));
                for (const auto& [id, value] : globals.values)
                    print(id + " [" + std::string(1, value.type) + "] = " + std::to_string(value.value));
            }
        }
        else if (command == "/mt weather")
        {
            for (const auto& [id, state] : session.regionalWeather())
                print(id + " / target " + std::to_string(state.target) + " / revision " + std::to_string(state.revision)
                    + (state.owner ? (session.isLocalPlayer(state.owner) ? " / local owner" : " / remote owner") : " / frozen"));
            if (session.regionalWeather().empty()) print("No regional weather received.");
        }
        else if (command == "/mt world")
        {
            const auto& world = session.sharedWorld();
            if (!world.revision) print("No shared world checkpoint received.");
            else
            {
                const auto owner = session.roster().find(world.owner);
                const auto name = !world.owner ? std::string("frozen") : session.isLocalPlayer(world.owner) ? std::string("local")
                    : owner == session.roster().end() ? std::string("remote") : owner->second.name;
                print("Shared world revision " + std::to_string(world.revision) + " / owner " + name);
                print("Days passed: " + std::to_string(world.values.daysPassed) + " / hour: " + std::to_string(world.values.hour)
                    + " / time scale: " + std::to_string(world.values.timeScale));
                print("Publisher weather: " + std::to_string(world.values.weather) + " / next: " + std::to_string(world.values.nextWeather));
                if (MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_Running)
                {
                    const auto native = MWBase::Environment::get().getWorld();
                    const auto stamp = native->getTimeStamp();
                    const double local = static_cast<double>(stamp.getDay()) * 24.0 + stamp.getHour();
                    const double drift = worldHours(world.values) - local;
                    const auto plan = planWorldTime(local, native->getTimeManager()->getGameTimeScale(), world,
                        world.owner && session.isLocalPlayer(world.owner), 0.1);
                    const char* mode = plan.mode == WorldTimeMode::CatchUp ? "catch-up"
                        : plan.mode == WorldTimeMode::Follow ? "follow" : plan.mode == WorldTimeMode::Hold ? "hold"
                        : plan.mode == WorldTimeMode::Incompatible ? "incompatible save; local clock" : "local";
                    print("Clock drift (game minutes): " + std::to_string(drift * 60.0) + " / mode: " + mode);
                }
                print("World clock follows confirmed time without rewinding; weather is observation only.");
            }
        }
        else if (command == "/mt questauthority")
        {
            for (const auto& [id, entry] : session.questAuthority().entries)
            {
                const auto owner = session.roster().find(entry.owner);
                const auto name = owner == session.roster().end() ? std::string("unavailable") : owner->second.name;
                const char* status = entry.status == QuestAuthorityStatus::Active ? "active"
                    : entry.status == QuestAuthorityStatus::Conflict ? "conflict" : "frozen";
                print(id + " : " + std::to_string(entry.stage.index) + " / " + entry.stage.info
                    + " [" + status + "] owner " + name + (entry.finished ? " (finished)" : "")
                    + (entry.rewardObserved ? " (reward evidence only)" : ""));
            }
            if (session.questAuthority().entries.empty()) print("No authoritative quest paths received.");
        }
        else if (command == "/mt questrewards")
        {
            for (const auto& [owner, snapshot] : session.remoteJournals())
            {
                const auto person = session.roster().find(owner);
                const auto name = person == session.roster().end() ? std::string("Remote player") : person->second.name;
                print(name + ": " + std::to_string(snapshot.values.rewards.size()) + " observed reward candidates"
                    + (snapshot.values.rewardHistoryComplete ? "" : " (partial evidence)"));
                for (const auto& reward : snapshot.values.rewards)
                {
                    print(reward.stage.quest + " / " + reward.stage.info + " : " + std::to_string(reward.stage.index));
                    for (const auto& [id, count] : reward.gains) print("  " + id + " +" + std::to_string(count));
                }
            }
            if (session.remoteJournals().empty()) print("No remote journal evidence received.");
            print("Observed net inventory gains only; no items are granted or transferred.");
        }
        else if (command == "/mt dialogues" || command == "/mt dialoguetopics" || command == "/mt dialoguechoices")
        {
            unsigned active = 0;
            for (const auto& [owner, dialogue] : session.remoteDialogues())
            {
                if (!session.isDialogueFresh(owner)) continue;
                const auto person = session.roster().find(owner);
                const auto name = person == session.roster().end() ? std::string("Remote player") : person->second.name;
                const auto& actor = dialogue.values;
                print(name + " is talking to " + actor.baseId + " (ref "
                    + std::to_string(actor.contentFile) + ":" + std::to_string(actor.reference)
                    + ", cell " + actor.cell.id + (actor.cell.kind == CellKind::Exterior
                    ? " [" + std::to_string(actor.cell.x) + "," + std::to_string(actor.cell.y) + "]" : "") + ")"
                    + " | Last topic: " + (actor.topicId.empty() ? std::string("(none)") : actor.topicId));
                const auto& c = actor.choices;
                if (c.awaiting)
                {
                    std::string offered = "  Awaiting answer; choice IDs:";
                    for (auto id : c.offered) offered += " " + std::to_string(id);
                    if (!c.complete) offered += " (partial)";
                    print(offered);
                }
                if (c.selection) print("  Last selected choice: " + std::to_string(c.selected)
                    + " (selection " + std::to_string(c.selection) + ")");
                ++active;
            }
            if (!active) print("No active remote dialogue sessions.");
        }
        else if (command == "/mt topics")
        {
            for (const auto& [owner, journal] : session.remoteJournals())
            {
                const auto person = session.roster().find(owner);
                const auto name = person == session.roster().end() ? std::string("Remote player") : person->second.name;
                print(name + ": " + std::to_string(journal.values.topics.size()) + " recorded topics"
                    + (journal.values.complete ? "" : " (partial journal)"));
                for (const auto& id : journal.values.topics) print(id);
            }
            if (session.remoteJournals().empty()) print("No remote journals received.");
        }
        else if (command == "/mt objects")
        {
            for (const auto& [owner, batch] : session.objectSnapshots())
                print("Cell " + batch.cell.id + (batch.cell.kind == CellKind::Exterior
                    ? " [" + std::to_string(batch.cell.x) + "," + std::to_string(batch.cell.y) + "]" : "")
                    + (session.isLocalPlayer(owner.first)
                        ? (session.hasLocalObjectAuthority(batch.cell) ? " [local authority]" : " [local grant expired]")
                        : " [remote authority]")
                    + ": " + std::to_string(batch.objects.size()) + " object records"
                    + (batch.complete ? " (complete)" : " (partial)"));
            if (session.objectSnapshots().empty()) print("No object snapshots received.");
        }
        else if (command == "/mt players")
        {
            print("Players: " + std::to_string(session.roster().size()));
            std::vector<std::pair<RemotePlayerId, PlayerIdentity>> players(session.roster().begin(), session.roster().end());
            std::sort(players.begin(), players.end(), [](const auto& a, const auto& b) {
                return a.second.slot < b.second.slot;
            });
            for (const auto& [guid, person] : players)
            {
                std::string label = "[" + std::to_string(person.slot) + "] " + person.name;
                if (session.isLocalPlayer(guid)) label += " [you]";
                else
                {
                    if (session.isMuted(guid)) label += " [muted]";
                    const auto remote = session.remoteSnapshots().find(guid);
                    if (remote != session.remoteSnapshots().end())
                    {
                        const auto& cell = remote->second.cell;
                        if (cell.kind == CellKind::Unavailable) label += " | loading";
                        else if (cell.kind == CellKind::Interior) label += " | " + cell.id;
                        else label += " | " + cell.id + " (" + std::to_string(cell.x) + ", " + std::to_string(cell.y) + ")";
                    }
                    else label += " | awaiting snapshot";
                }
                print(label);
            }
        }
        else if (command.starts_with("/mt say "))
        {
            if (!session.sendChat(command.substr(8)))
                print("Message not sent: wait for session, use 1-256 UTF-8 bytes, and send at most once per second.");
        }
        else if (command.starts_with("/mt mute ") || command.starts_with("/mt unmute "))
        {
            const bool mute = command.starts_with("/mt mute ");
            const auto arg = command.substr(mute ? 9 : 11);
            std::uint16_t slot{};
            const auto [end, error] = std::from_chars(arg.data(), arg.data() + arg.size(), slot);
            if (arg.empty() || error != std::errc{} || end != arg.data() + arg.size() || !session.setMuted(slot, mute))
                print("Use a remote player's slot from /mt players.");
            else print(mute ? "Player muted for this session." : "Player unmuted.");
        }
        else print("Unknown command. Use /mt help.");
        return true;
    }
    inline void showInteractionEvents(ClientSession& session, MWGui::WindowManager& ui, bool notify = false)
    {
        unsigned joined = 0, left = 0;
        for (const auto& event : session.takeInteractionEvents())
        {
            const std::string label = "[" + std::to_string(event.identity.slot) + "] " + event.identity.name;
            using Kind = ClientSession::InteractionEvent::Kind;
            if (!session.isLocalPlayer(event.guid))
            {
                if (event.kind == Kind::Joined) ++joined;
                if (event.kind == Kind::Left) ++left;
            }
            const auto text = event.kind == Kind::Joined ? label + " joined"
                : event.kind == Kind::Left ? label + " left" : label + ": " + event.text;
            // Console::print escapes MyGUI tags. Never execute remote strings.
            ui.printToConsole("[MT] " + text + "\n", MWBase::WindowManager::sConsoleColor_Info);
        }
        // Coalesce bursts into one notification. Remote chat stays in the escaped console.
        if (notify && (joined || left))
        {
            std::string message = "Morrowind Together:";
            if (joined) message += " joined " + std::to_string(joined);
            if (left) message += " left " + std::to_string(left);
            ui.messageBox(message, MWGui::ShowInDialogueMode_Never);
        }
    }
}
