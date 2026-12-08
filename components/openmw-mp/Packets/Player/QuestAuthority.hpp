#pragma once
#include <components/openmw-mp/QuestAuthority.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_QUEST_AUTHORITY <= 255);
    inline constexpr unsigned maxQuestAuthorityPacketBytes = 40000;
    inline bool writeQuestAuthority(RakNet::BitStream& out, RakNet::RakNetGUID server, const QuestAuthoritySnapshot& value)
    {
        if (!validQuestAuthority(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_QUEST_AUTHORITY)); out.Write(server); out.Write(value.revision);
        out.Write(static_cast<std::uint16_t>(value.entries.size()));
        for (const auto& [id, entry] : value.entries)
        {
            writeAppearanceId(out, id); writeAppearanceId(out, entry.stage.info); out.Write(entry.stage.index);
            out.Write(entry.owner); out.Write(entry.journalRevision);
            out.Write(static_cast<std::uint8_t>(entry.status));
            out.Write(static_cast<std::uint8_t>((entry.finished ? 1 : 0) | (entry.rewardObserved ? 2 : 0)));
        }
        return true;
    }
    inline bool readQuestAuthority(RakNet::BitStream& in, QuestAuthoritySnapshot& result)
    {
        QuestAuthoritySnapshot next;
        std::uint16_t count{};
        if (!in.Read(next.revision) || !in.Read(count) || count > maxAuthorityQuests) return false;
        for (unsigned i = 0; i < count; ++i)
        {
            QuestAuthorityEntry e; std::uint8_t status{}, flags{};
            if (!readAppearanceId(in, e.stage.quest) || !readAppearanceId(in, e.stage.info)
                || !in.Read(e.stage.index) || !in.Read(e.owner) || !in.Read(e.journalRevision)
                || !in.Read(status) || status > 2 || !in.Read(flags) || flags > 3) return false;
            e.status = static_cast<QuestAuthorityStatus>(status); e.finished = (flags & 1) != 0; e.rewardObserved = (flags & 2) != 0;
            const auto id = e.stage.quest;
            if (!next.entries.emplace(id, std::move(e)).second) return false;
        }
        if (in.GetNumberOfUnreadBits() || !validQuestAuthority(next)) return false;
        result = std::move(next); return true;
    }
}
