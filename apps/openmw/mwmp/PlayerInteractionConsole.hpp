#pragma once
#include "ClientSession.hpp"
#include "PlayerJournalCapture.hpp"
#include "../mwgui/windowmanagerimp.hpp"
#include <charconv>
#include <string_view>

namespace mwmp
{
    inline bool handleInteractionCommand(std::string_view command, ClientSession& session, MWGui::WindowManager& ui)
    {
        if (command != "/mt" && !command.starts_with("/mt ")) return false;
        const auto print = [&](const std::string& text) {
            ui.printToConsole("[MT] " + text + "\n", MWBase::WindowManager::sConsoleColor_Info);
        };
        if (command == "/mt disconnect")
        {
            session.disconnect();
            print("Disconnected. /mt reconnect to join again.");
        }
        else if (command == "/mt reconnect")
        {
            if (session.isConnected()) print("Already connected; disconnect first.");
            else
            {
                const int result = session.reconnect();
                if (result == 0) print("Handshake sent. Waiting for player presence.");
                else print("Reconnect failed (" + std::to_string(result) + "). Retry with /mt reconnect.");
            }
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
        else if (command == "/mt journal")
        {
            const auto* native = MWBase::Environment::get().getJournal();
            if (!native) { print("Local journal unavailable."); return true; }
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
            for (const auto& [guid, person] : session.roster())
                print("[" + std::to_string(person.slot) + "] " + person.name);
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
        else print("/mt players | /mt say <message> | /mt mute <slot> | /mt unmute <slot> | /mt disconnect | /mt reconnect | /mt npcs | /mt npcstatus | /mt objects | /mt objectstatus | /mt quests | /mt journal | /mt topics");
        return true;
    }
    inline void showInteractionEvents(ClientSession& session, MWGui::WindowManager& ui)
    {
        for (const auto& event : session.takeInteractionEvents())
        {
            const std::string label = "[" + std::to_string(event.identity.slot) + "] " + event.identity.name;
            using Kind = ClientSession::InteractionEvent::Kind;
            const auto text = event.kind == Kind::Joined ? label + " joined"
                : event.kind == Kind::Left ? label + " left" : label + ": " + event.text;
            // Console::print escapes MyGUI tags. Never execute remote strings.
            ui.printToConsole("[MT] " + text + "\n", MWBase::WindowManager::sConsoleColor_Info);
        }
    }
}
