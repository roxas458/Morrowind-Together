#pragma once
#include <components/openmw-mp/PlayerInventory.hpp>
#include <set>

namespace mwmp
{
    inline constexpr unsigned maxJournalQuests = 64, maxJournalTopics = 64;
    struct QuestProgress
    {
        std::int32_t index = 0;
        bool finished = false;
        bool operator==(const QuestProgress&) const = default;
    };
    struct JournalValues
    {
        std::map<std::string, QuestProgress> quests;
        std::set<std::string> topics;
        bool complete = true;
        bool operator==(const JournalValues&) const = default;
    };
    struct PlayerJournal
    {
        std::uint32_t revision = 0;
        JournalValues values;
    };
    inline bool validJournalId(std::string_view id)
    {
        if (id.empty() || id.size() > 128 || id != canonicalInventoryId(id)) return false;
        for (unsigned char c : id) if (c < 32 || c == 127) return false;
        return true;
    }
    inline bool validJournal(const PlayerJournal& value)
    {
        if (!value.revision || value.values.quests.size() > maxJournalQuests
            || value.values.topics.size() > maxJournalTopics) return false;
        for (const auto& [id, state] : value.values.quests)
            if (!validJournalId(id)) return false;
        for (const auto& id : value.values.topics)
            if (!validJournalId(id)) return false;
        return true;
    }
}
