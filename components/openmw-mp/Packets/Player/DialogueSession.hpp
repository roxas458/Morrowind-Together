#pragma once
#include <components/openmw-mp/DialogueSession.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_DIALOGUE_SESSION <= 255);
    inline constexpr unsigned maxDialoguePacketBytes = 1024;
    inline bool writeDialogueSession(RakNet::BitStream& out, RakNet::RakNetGUID guid, const DialogueSession& value)
    {
        if (!validDialogueSession(value)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_DIALOGUE_SESSION));
        out.Write(guid); out.Write(value.revision);
        out.Write(static_cast<std::uint8_t>(value.values.active));
        if (value.values.active)
        {
            writeCell(out, value.values.cell);
            out.Write(value.values.contentFile); out.Write(value.values.reference);
            writeAppearanceId(out, value.values.baseId);
            writeAppearanceId(out, value.values.topicId);
            const auto& c = value.values.choices;
            out.Write(static_cast<std::uint8_t>((c.awaiting ? 1 : 0) | (c.complete ? 2 : 0)));
            out.Write(c.selection); out.Write(c.selected);
            out.Write(static_cast<std::uint8_t>(c.offered.size()));
            for (auto id : c.offered) out.Write(id);
        }
        return true;
    }
    inline bool readDialogueSession(RakNet::BitStream& in, DialogueSession& result)
    {
        DialogueSession next;
        std::uint8_t active{};
        if (!in.Read(next.revision) || !in.Read(active) || active > 1) return false;
        next.values.active = active != 0;
        if (next.values.active && (!readCell(in, next.values.cell) || !in.Read(next.values.contentFile)
            || !in.Read(next.values.reference) || !readAppearanceId(in, next.values.baseId)
            || !readAppearanceId(in, next.values.topicId))) return false;
        if (next.values.active)
        {
            auto& c = next.values.choices;
            std::uint8_t flags{}, count{};
            if (!in.Read(flags) || flags > 3 || !in.Read(c.selection) || !in.Read(c.selected)
                || !in.Read(count) || count > maxDialogueChoices) return false;
            c.awaiting = (flags & 1) != 0; c.complete = (flags & 2) != 0;
            for (unsigned i = 0; i < count; ++i)
            {
                std::int32_t id{};
                if (!in.Read(id)) return false;
                c.offered.push_back(id);
            }
        }
        if (in.GetNumberOfUnreadBits() != 0 || !validDialogueSession(next)) return false;
        result = std::move(next); return true;
    }
}
