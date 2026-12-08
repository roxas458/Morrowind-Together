#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <components/openmw-mp/PlayerCell.hpp>
#include <chrono>

namespace mwmp
{
    struct DialogueValues
    {
        bool active = false;
        PlayerCell cell;
        std::int32_t contentFile = -1;
        std::uint32_t reference = 0;
        std::string baseId;
        // Last observed topic of this conversation, not a remote script command.
        std::string topicId;
        bool operator==(const DialogueValues&) const = default;
    };
    struct DialogueSession
    {
        std::uint32_t revision = 0;
        DialogueValues values;
    };
    inline constexpr auto dialogueHeartbeat = std::chrono::seconds(1);
    inline constexpr auto dialogueTimeout = std::chrono::seconds(3);
    inline bool dialogueFresh(std::chrono::steady_clock::time_point received, std::chrono::steady_clock::time_point now)
    { return now >= received && now - received < dialogueTimeout; }
    inline bool validDialogueSession(const DialogueSession& value)
    {
        if (!value.revision) return false;
        const auto& d = value.values;
        if (!d.active) return d == DialogueValues{};
        return validCell(d.cell) && d.cell.kind != CellKind::Unavailable
            && d.contentFile >= 0 && d.contentFile < 1000 && d.reference && validJournalId(d.baseId)
            && (d.topicId.empty() || validJournalId(d.topicId));
    }
}
