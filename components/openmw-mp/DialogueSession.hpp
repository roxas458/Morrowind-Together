#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <components/openmw-mp/PlayerCell.hpp>
#include <chrono>
#include <map>
#include <optional>

namespace mwmp
{
    inline constexpr unsigned maxDialogueChoices = 32;
    struct DialogueChoiceState
    {
        bool awaiting = false;
        bool complete = true;
        std::vector<std::int32_t> offered;
        std::uint32_t selection = 0;
        std::int32_t selected = 0;
        bool operator==(const DialogueChoiceState&) const = default;
    };
    inline bool validDialogueChoices(const DialogueChoiceState& c)
    {
        if ((!c.selection && c.selected != 0) || c.offered.size() > maxDialogueChoices) return false;
        if (!c.awaiting && (!c.offered.empty() || !c.complete)) return false;
        if (!c.complete && c.offered.size() != maxDialogueChoices) return false;
        return std::set<std::int32_t>(c.offered.begin(), c.offered.end()).size() == c.offered.size();
    }
    struct DialogueValues
    {
        bool active = false;
        PlayerCell cell;
        std::int32_t contentFile = -1;
        std::uint32_t reference = 0;
        std::string baseId;
        // Last observed topic of this conversation, not a remote script command.
        std::string topicId;
        DialogueChoiceState choices;
        bool operator==(const DialogueValues&) const = default;
    };
    // A placed reference keeps its identity across cell moves. Record names and
    // actor positions supplied by peers cannot create a second writer.
    inline bool sameDialogueReference(const DialogueValues& a, const DialogueValues& b)
    {
        return a.active && b.active && a.contentFile == b.contentFile && a.reference == b.reference;
    }
    inline bool sameDialogueActor(const DialogueValues& a, const DialogueValues& b)
    {
        return sameDialogueReference(a, b) && a.cell == b.cell && a.baseId == b.baseId;
    }
    struct DialogueSession
    {
        std::uint32_t revision = 0;
        DialogueValues values;
    };
    inline constexpr auto dialogueHeartbeat = std::chrono::seconds(1);
    inline constexpr auto dialogueTimeout = std::chrono::seconds(5);
    inline constexpr auto dialogueOpeningTimeout = std::chrono::seconds(4);
    inline bool dialogueFresh(std::chrono::steady_clock::time_point received, std::chrono::steady_clock::time_point now)
    { return received != std::chrono::steady_clock::time_point{} && now >= received && now - received < dialogueTimeout; }
    // The ordered reliable transport can deliver an earlier acknowledgement
    // after a newer heartbeat was submitted. Retain the exact submission time
    // and values for a bounded set of in-flight revisions.
    class DialogueRequests
    {
        using Clock = std::chrono::steady_clock;
        struct Request { DialogueValues values; Clock::time_point sent; };
        std::map<std::uint32_t, Request> mRequests;
    public:
        void clear() { mRequests.clear(); }
        void remember(const DialogueSession& request, Clock::time_point now)
        {
            std::erase_if(mRequests, [&](const auto& entry) { return !dialogueFresh(entry.second.sent, now); });
            mRequests.insert_or_assign(request.revision, Request{request.values, now});
            while (mRequests.size() > 16) mRequests.erase(mRequests.begin());
        }
        std::optional<Clock::time_point> acknowledge(const DialogueSession& reply, std::uint32_t accepted,
            Clock::time_point now)
        {
            const auto request = mRequests.find(reply.revision);
            if (reply.revision <= accepted || request == mRequests.end()
                || (reply.values.active && reply.values != request->second.values)
                || !dialogueFresh(request->second.sent, now)) return {};
            const auto sent = request->second.sent;
            mRequests.erase(mRequests.begin(), mRequests.upper_bound(reply.revision));
            return sent;
        }
    };
    inline bool validDialogueSession(const DialogueSession& value)
    {
        if (!value.revision) return false;
        const auto& d = value.values;
        if (!d.active) return d == DialogueValues{};
        return validCell(d.cell) && d.cell.kind != CellKind::Unavailable
            && d.contentFile >= 0 && d.contentFile < 1000 && d.reference && validJournalId(d.baseId)
            && (d.topicId.empty() || validJournalId(d.topicId)) && validDialogueChoices(d.choices);
    }
}
