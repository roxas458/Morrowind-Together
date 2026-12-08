#pragma once
#include <components/openmw-mp/PlayerJournal.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_PLAYER_JOURNAL <= 255);
    inline constexpr unsigned maxJournalPacketBytes = 36000;
    inline bool writeJournal(RakNet::BitStream& out, RakNet::RakNetGUID guid, const PlayerJournal& value)
    {
        if (!validJournal(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_JOURNAL));
        out.Write(guid); out.Write(value.revision);
        out.Write(static_cast<std::uint8_t>(value.values.complete));
        out.Write(static_cast<std::uint8_t>(value.values.quests.size()));
        for (const auto& [id, state] : value.values.quests)
        {
            writeAppearanceId(out, id);
            out.Write(state.index); out.Write(static_cast<std::uint8_t>(state.finished));
        }
        out.Write(static_cast<std::uint8_t>(value.values.topics.size()));
        for (const auto& id : value.values.topics) writeAppearanceId(out, id);
        out.Write(static_cast<std::uint8_t>(value.values.historyComplete));
        out.Write(static_cast<std::uint8_t>(value.values.history.size()));
        for (const auto& entry : value.values.history)
        {
            writeAppearanceId(out, entry.quest); writeAppearanceId(out, entry.info); out.Write(entry.index);
        }
        return true;
    }
    inline bool readJournal(RakNet::BitStream& in, PlayerJournal& result)
    {
        PlayerJournal next;
        std::uint8_t complete{}, count{};
        if (!in.Read(next.revision) || !in.Read(complete) || complete > 1
            || !in.Read(count) || count > maxJournalQuests) return false;
        next.values.complete = complete != 0;
        for (unsigned i = 0; i < count; ++i)
        {
            std::string id; QuestProgress state; std::uint8_t finished{};
            if (!readAppearanceId(in, id) || !in.Read(state.index) || !in.Read(finished) || finished > 1) return false;
            state.finished = finished != 0;
            if (!next.values.quests.emplace(std::move(id), state).second) return false;
        }
        if (!in.Read(count) || count > maxJournalTopics) return false;
        for (unsigned i = 0; i < count; ++i)
        {
            std::string id;
            if (!readAppearanceId(in, id) || !next.values.topics.emplace(std::move(id)).second) return false;
        }
        if (!in.Read(complete) || complete > 1 || !in.Read(count) || count > maxJournalHistory) return false;
        next.values.historyComplete = complete != 0;
        for (unsigned i = 0; i < count; ++i)
        {
            JournalRecord entry;
            if (!readAppearanceId(in, entry.quest) || !readAppearanceId(in, entry.info) || !in.Read(entry.index)) return false;
            next.values.history.push_back(std::move(entry));
        }
        if (in.GetNumberOfUnreadBits() != 0 || !validJournal(next)) return false;
        result = std::move(next); return true;
    }
}
