#include "ClientSession.hpp"
#include <components/openmw-mp/Packets/PacketPreInit.hpp>
#include <components/openmw-mp/Packets/System/PacketSystemHandshake.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/version/version.hpp>
#include <RakPeerInterface.h>
#include <MessageIdentifiers.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <iostream>
#include <memory>
#include <string_view>
#include <thread>

namespace
{
    struct PeerDeleter
    {
        void operator()(RakNet::RakPeerInterface* peer) const
        {
            peer->Shutdown(300);
            RakNet::RakPeerInterface::DestroyInstance(peer);
        }
    };
    template<class T> bool parseNumber(std::string_view text, T& result)
    {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result);
        return error == std::errc{} && end == text.data() + text.size();
    }
}

int mwmp::runClientConnectionCheck(int argc, char** argv)
{
    // Keep this endpoint diagnostic local until the old gameplay handlers are migrated.
    // Syntax: executable --mt-connect-check PORT DATAFILE CRC32 NAME
    if (argc != 6 || std::string_view(argv[1]) != "--mt-connect-check")
    {
        std::cerr << "Usage: --mt-connect-check PORT DATAFILE CRC32 NAME\n";
        return 1;
    }
    unsigned short port{};
    std::uint32_t crc{};
    const std::string file = argv[3], name = argv[5];
    if (!parseNumber(argv[2], port) || port == 0 || !parseNumber(argv[4], crc)
        || file.empty() || file.size() > 256 || name.empty() || name.size() > 32)
        return 1;
    LOG_INIT(0);
    std::unique_ptr<RakNet::RakPeerInterface, PeerDeleter> peer(RakNet::RakPeerInterface::GetInstance());
    RakNet::SocketDescriptor socket(0, "127.0.0.1");
    if (peer->Startup(1, &socket, 1) != RakNet::CRABNET_STARTED) return 2;
    std::string hash(Version::getCommitHash());
    hash.erase(std::remove(hash.begin(), hash.end(), '\r'), hash.end());
    const std::string version = std::string(TES3MP_VERSION) + std::to_string(TES3MP_PROTO_VERSION) + hash;
    if (peer->Connect("127.0.0.1", port, version.c_str(), static_cast<int>(version.size()))
            != RakNet::CONNECTION_ATTEMPT_STARTED) return 3;
    enum class Stage { Connecting, PreInit, Handshake, Sent };
    Stage stage = Stage::Connecting;
    RakNet::SystemAddress server;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    auto sentAt = deadline;
    while (std::chrono::steady_clock::now() < deadline)
    {
        while (auto* raw = peer->Receive())
        {
            struct PacketDeleter { RakNet::RakPeerInterface* peer; void operator()(RakNet::Packet* p) const { peer->DeallocatePacket(p); } };
            std::unique_ptr<RakNet::Packet, PacketDeleter> packet(raw, {peer.get()});
            if (!packet->data || packet->length == 0) continue;
            const auto id = packet->data[0];
            if (id == ID_CONNECTION_ATTEMPT_FAILED || id == ID_INVALID_PASSWORD
                || id == ID_INCOMPATIBLE_PROTOCOL_VERSION || id == ID_NO_FREE_INCOMING_CONNECTIONS
                || id == ID_DISCONNECTION_NOTIFICATION || id == ID_CONNECTION_LOST)
            {
                std::cerr << "MT_CLIENT_REJECTED " << static_cast<int>(id) << std::endl;
                return 4;
            }
            if (stage == Stage::Connecting && id == ID_CONNECTION_REQUEST_ACCEPTED)
            {
                server = packet->systemAddress;
                PacketPreInit::PluginContainer files{{file, {crc}}};
                PacketPreInit pre(peer.get());
                RakNet::BitStream out;
                pre.setGUID(peer->GetMyGUID());
                pre.setChecksums(&files);
                pre.SetSendStream(&out);
                if (!pre.Send(server)) return 5;
                std::cout << "MT_CLIENT_TRANSPORT_OK" << std::endl;
                stage = Stage::PreInit;
                continue;
            }
            if (packet->systemAddress != server) continue;
            if (stage == Stage::PreInit && id == ID_GAME_PREINIT)
            {
                if (packet->length < BasePacket::headerSize()) return 6;
                RakNet::BitStream in(packet->data, packet->length, false);
                in.IgnoreBytes(BasePacket::headerSize());
                PacketPreInit::PluginContainer response;
                PacketPreInit pre(peer.get());
                pre.setChecksums(&response);
                pre.Packet(&in, false);
                if (!pre.isPacketValid() || !response.empty())
                {
                    std::cerr << "MT_CLIENT_DATA_REJECTED" << std::endl;
                    return 6;
                }
                std::cout << "MT_CLIENT_DATA_ACCEPTED" << std::endl;
                stage = Stage::Handshake;
                continue;
            }
            if (stage == Stage::Handshake && id == ID_SYSTEM_HANDSHAKE)
            {
                if (packet->length != BasePacket::headerSize()) return 7;
                BaseSystem system(peer->GetMyGUID());
                system.playerName = name;
                system.serverPassword = TES3MP_DEFAULT_PASSW;
                PacketSystemHandshake handshake(peer.get());
                RakNet::BitStream out;
                handshake.setSystem(&system);
                handshake.SetSendStream(&out);
                if (!handshake.Send(server)) return 7;
                std::cout << "MT_CLIENT_HANDSHAKE_SENT" << std::endl;
                stage = Stage::Sent;
                sentAt = std::chrono::steady_clock::now();
            }
        }
        // Server confirmation is asserted independently by the integration runner.
        if (stage == Stage::Sent && std::chrono::steady_clock::now() - sentAt >= std::chrono::milliseconds(500))
        {
            peer->CloseConnection(server, true);
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::cerr << "MT_CLIENT_TIMEOUT stage=" << static_cast<int>(stage) << std::endl;
    return 8;
}
