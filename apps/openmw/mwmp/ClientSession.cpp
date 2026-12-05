#include "ClientSession.hpp"
#include <components/openmw-mp/Packets/PacketPreInit.hpp>
#include <components/openmw-mp/Packets/System/PacketSystemHandshake.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/version/version.hpp>
#include <RakPeerInterface.h>
#include <MessageIdentifiers.h>
#include <boost/crc.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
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
    struct PacketDeleter
    {
        RakNet::RakPeerInterface* peer;
        void operator()(RakNet::Packet* packet) const { peer->DeallocatePacket(packet); }
    };
    template<class T> bool parseNumber(std::string_view text, T& result)
    {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result);
        return error == std::errc{} && end == text.data() + text.size();
    }
    bool failure(unsigned char id)
    {
        return id == ID_CONNECTION_ATTEMPT_FAILED || id == ID_INVALID_PASSWORD
            || id == ID_INCOMPATIBLE_PROTOCOL_VERSION || id == ID_NO_FREE_INCOMING_CONNECTIONS
            || id == ID_DISCONNECTION_NOTIFICATION || id == ID_CONNECTION_LOST;
    }
}

std::uint32_t mwmp::clientFileChecksum(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open content file for CRC32: " + path.string());
    boost::crc_32_type crc;
    std::array<char, 65536> buffer{};
    while (input.read(buffer.data(), buffer.size()) || input.gcount() != 0)
        crc.process_bytes(buffer.data(), static_cast<std::size_t>(input.gcount()));
    if (input.bad() || !input.eof()) throw std::runtime_error("Content checksum read failed");
    return crc.checksum();
}

struct mwmp::ClientSession::Impl
{
    std::unique_ptr<RakNet::RakPeerInterface, PeerDeleter> peer;
    RakNet::SystemAddress server;
    bool connected = false;
};

mwmp::ClientSession::ClientSession() : mImpl(std::make_unique<Impl>()) {}
mwmp::ClientSession::~ClientSession() { disconnect(); }

void mwmp::ClientSession::disconnect()
{
    if (mImpl->peer && mImpl->connected)
        mImpl->peer->CloseConnection(mImpl->server, true);
    mImpl->connected = false;
    mImpl->peer.reset();
}

int mwmp::ClientSession::connect(unsigned short port, const ClientManifest& manifest, const std::string& name)
{
    disconnect();
    if (!port || manifest.empty() || manifest.size() > 1000 || name.empty() || name.size() > 32)
        return 1;
    PacketPreInit::PluginContainer files;
    for (const auto& [file, crc] : manifest)
    {
        if (file.empty() || file.size() > 256) return 1;
        files.emplace_back(file, PacketPreInit::HashList{crc});
    }
    auto& peer = mImpl->peer;
    peer.reset(RakNet::RakPeerInterface::GetInstance());
    RakNet::SocketDescriptor socket(0, "127.0.0.1");
    if (peer->Startup(1, &socket, 1) != RakNet::CRABNET_STARTED) return 2;
    std::string hash(Version::getCommitHash());
    hash.erase(std::remove(hash.begin(), hash.end(), '\r'), hash.end());
    const std::string version = std::string(TES3MP_VERSION) + std::to_string(TES3MP_PROTO_VERSION) + hash;
    if (peer->Connect("127.0.0.1", port, version.c_str(), static_cast<int>(version.size()))
            != RakNet::CONNECTION_ATTEMPT_STARTED) return 3;
    enum class Stage { Connecting, PreInit, Handshake };
    Stage stage = Stage::Connecting;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (std::chrono::steady_clock::now() < deadline)
    {
        while (auto* raw = peer->Receive())
        {
            std::unique_ptr<RakNet::Packet, PacketDeleter> packet(raw, {peer.get()});
            if (!packet->data || packet->length == 0) continue;
            const auto id = packet->data[0];
            if (failure(id))
            {
                std::cerr << "MT_CLIENT_REJECTED " << static_cast<int>(id) << std::endl;
                return 4;
            }
            if (stage == Stage::Connecting && id == ID_CONNECTION_REQUEST_ACCEPTED)
            {
                mImpl->server = packet->systemAddress;
                PacketPreInit pre(peer.get());
                RakNet::BitStream out;
                pre.setGUID(peer->GetMyGUID());
                pre.setChecksums(&files);
                pre.SetSendStream(&out);
                if (!pre.Send(mImpl->server)) return 5;
                std::cout << "MT_CLIENT_TRANSPORT_OK" << std::endl;
                stage = Stage::PreInit;
                continue;
            }
            if (packet->systemAddress != mImpl->server) continue;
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
                if (!handshake.Send(mImpl->server)) return 7;
                std::cout << "MT_CLIENT_HANDSHAKE_SENT" << std::endl;
                mImpl->connected = true;
                return 0; // No application ACK in protocol 12; server log verifies acceptance.
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::cerr << "MT_CLIENT_TIMEOUT stage=" << static_cast<int>(stage) << std::endl;
    return 8;
}

bool mwmp::ClientSession::poll()
{
    if (!mImpl->connected || !mImpl->peer) return false;
    // Do not process game packets until the legacy processors have been migrated.
    // Bound work per frame to prevent a packet backlog from stalling rendering.
    for (unsigned i = 0; i < 128; ++i)
    {
        auto* raw = mImpl->peer->Receive();
        if (!raw) break;
        std::unique_ptr<RakNet::Packet, PacketDeleter> packet(raw, {mImpl->peer.get()});
        if (packet->length && packet->systemAddress == mImpl->server && failure(packet->data[0]))
        {
            mImpl->connected = false;
            return false;
        }
    }
    if (mImpl->peer->GetConnectionState(mImpl->server) != RakNet::IS_CONNECTED)
    {
        mImpl->connected = false;
        return false;
    }
    return true;
}

int mwmp::runClientConnectionCheck(int argc, char** argv)
{
    try
    {
        unsigned short port{};
        ClientManifest manifest;
        std::string name;
        if (argc == 6 && std::string_view(argv[1]) == "--mt-connect-check")
        {
            std::uint32_t crc{};
            if (!parseNumber(argv[2], port) || !parseNumber(argv[4], crc)) return 1;
            manifest.emplace_back(argv[3], crc);
            name = argv[5];
        }
        else if (argc == 5 && std::string_view(argv[1]) == "--mt-file-check")
        {
            if (!parseNumber(argv[2], port)) return 1;
            const std::filesystem::path path(argv[3]);
            manifest.emplace_back(path.filename().string(), clientFileChecksum(path));
            name = argv[4];
        }
        else
        {
            std::cerr << "Usage: --mt-connect-check PORT DATAFILE CRC32 NAME or --mt-file-check PORT PATH NAME\n";
            return 1;
        }
        ClientSession session;
        const int result = session.connect(port, manifest, name);
        if (result != 0) return result;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (!session.poll()) return 4;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        session.disconnect();
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "MT_CLIENT_ERROR " << e.what() << std::endl;
        return 1;
    }
}
