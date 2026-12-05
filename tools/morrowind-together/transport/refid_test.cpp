#include <components/openmw-mp/Packets/BasePacket.hpp>
#include <components/esm/refid.hpp>
#include <iostream>

class Probe final : public mwmp::BasePacket
{
public:
    Probe() : BasePacket(nullptr) {}
    using BasePacket::RW;
    void attach(RakNet::BitStream& stream) { Packet(&stream, false); }
};

int main()
{
    Probe p;
    for (auto id : {ESM::RefId{}, ESM::RefId::stringRefId("Iron_Sword"),
            ESM::RefId::esm3ExteriorCell(-3, 5), ESM::RefId::index(ESM::REC_SKIL, 7)})
    {
        RakNet::BitStream stream;
        p.attach(stream);
        if (!p.RW(id, true)) return 1;
        p.attach(stream);
        ESM::RefId decoded;
        if (!p.RW(decoded, false) || decoded != id || stream.GetNumberOfUnreadBits() != 0)
            return 2;
    }
    {
        RakNet::BitStream stream;
        p.attach(stream);
        auto id = ESM::RefId::generated(5);
        if (p.RW(id, true) || p.isPacketValid()) return 3;
    }
    {
        RakNet::BitStream stream;
        stream.Write(std::uint8_t{1});
        stream.Write(std::uint16_t{10});
        stream.Write("a", 1u);
        p.attach(stream);
        auto id = ESM::RefId::stringRefId("unchanged");
        if (p.RW(id, false) || p.isPacketValid() || id != ESM::RefId::stringRefId("unchanged"))
            return 4;
    }
    {
        RakNet::BitStream stream;
        stream.Write(std::uint8_t{255});
        p.attach(stream);
        ESM::RefId id;
        if (p.RW(id, false) || p.isPacketValid()) return 5;
    }
    {
        RakNet::BitStream stream;
        stream.Write(std::uint8_t{1});
        stream.Write(std::uint16_t{1025});
        p.attach(stream);
        ESM::RefId id;
        if (p.RW(id, false) || p.isPacketValid()) return 6;
    }
    std::cout << "Protocol 11 RefId tests passed\n";
    return 0;
}
