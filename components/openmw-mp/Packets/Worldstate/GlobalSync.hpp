#pragma once
#include <components/openmw-mp/GlobalSync.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>

namespace mwmp
{
    static_assert(ID_MT_GLOBAL_STATE <= 255);
    inline constexpr unsigned maxGlobalPacketBytes = 512;
    inline void writeGlobalValues(RakNet::BitStream& out, const SharedGlobals& values)
    {
        out.Write(static_cast<unsigned char>(values.size()));
        for (const auto& [id, v] : values)
        {
            writeAppearanceId(out, id); out.Write(static_cast<unsigned char>(v.type));
            if (v.type == 'f') out.Write(static_cast<float>(v.value));
            else out.Write(static_cast<std::int32_t>(v.value));
        }
    }
    inline bool readGlobalValues(RakNet::BitStream& in, SharedGlobals& result)
    {
        unsigned char count{};
        if (!in.Read(count) || count == 0 || count > sharedGlobalSchema.size()) return false;
        SharedGlobals values;
        for (unsigned i = 0; i < count; ++i)
        {
            std::string id; unsigned char type{};
            if (!readAppearanceId(in, id) || !in.Read(type)) return false;
            SharedGlobalValue value{static_cast<char>(type), 0.0};
            if (type == 'f')
            {
                float v{}; if (!in.Read(v)) return false; value.value = v;
            }
            else if (type == 's' || type == 'l')
            {
                std::int32_t v{}; if (!in.Read(v)) return false; value.value = v;
            }
            else return false;
            if (!validSharedGlobal(id, value) || !values.emplace(std::move(id), value).second) return false;
        }
        if (in.GetNumberOfUnreadBits()) return false;
        result = std::move(values); return true;
    }
    inline bool writeGlobals(RakNet::BitStream& out, RakNet::RakNetGUID guid, const GlobalProposal& v)
    {
        if (!validGlobalProposal(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_GLOBAL_PROPOSAL)); out.Write(guid);
        out.Write(v.sequence); out.Write(v.baseRevision); writeGlobalValues(out, v.values);
        return true;
    }
    inline bool readGlobals(RakNet::BitStream& in, GlobalProposal& result)
    {
        GlobalProposal v;
        if (!in.Read(v.sequence) || !v.sequence || !in.Read(v.baseRevision) || !readGlobalValues(in, v.values)) return false;
        result = std::move(v); return true;
    }
    inline bool writeGlobals(RakNet::BitStream& out, RakNet::RakNetGUID guid, const GlobalCheckpoint& v)
    {
        if (!validGlobalCheckpoint(v)) return false;
        out.Write(static_cast<unsigned char>(ID_MT_GLOBAL_STATE)); out.Write(guid);
        out.Write(v.revision); out.Write(v.owner); writeGlobalValues(out, v.values);
        return true;
    }
    inline bool readGlobals(RakNet::BitStream& in, GlobalCheckpoint& result)
    {
        GlobalCheckpoint v;
        if (!in.Read(v.revision) || !v.revision || !in.Read(v.owner) || !readGlobalValues(in, v.values)) return false;
        result = std::move(v); return true;
    }
}
