#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Packets/BasePacket.hpp>
#include <iostream>

class ProbePacket final : public mwmp::BasePacket
{
public:
    ProbePacket() : BasePacket(nullptr) { packetID = ID_SYSTEM_HANDSHAKE; }
};

int main()
{
    ProbePacket packet;
    if (packet.isPacketValid() || packet.Send() != 0)
    {
        std::cerr << "Unconfigured packet unexpectedly ready\n";
        return 1;
    }
    packet.Read();
    if (packet.isPacketValid())
        return 2;

    RakNet::RakNetGUID expected(123456);
    packet.setGUID(expected);
    RakNet::BitStream encoded;
    packet.Packet(&encoded, true);
    if (!packet.isPacketValid() || encoded.GetNumberOfBytesUsed() != packet.headerSize())
        return 3;

    unsigned char id = 0;
    RakNet::RakNetGUID actual;
    if (!encoded.Read(id) || !encoded.Read(actual)
        || id != ID_SYSTEM_HANDSHAKE || actual != expected)
        return 4;

    packet.Packet(nullptr, true);
    if (packet.isPacketValid())
        return 5;
    std::cout << "Original TES3MP packet header round-trip passed\n";
    return 0;
}
