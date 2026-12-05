#include <RakPeerInterface.h>
#include <MessageIdentifiers.h>
#include <components/openmw-mp/Version.hpp>
#include <components/version/version.hpp>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

int main(int argc, char** argv)
{
    if (argc != 2) return 1;
    const auto port = static_cast<unsigned short>(std::stoi(argv[1]));
    auto* peer = RakNet::RakPeerInterface::GetInstance();
    const auto finish = [peer](int result) {
        peer->Shutdown(300);
        RakNet::RakPeerInterface::DestroyInstance(peer);
        return result;
    };
    RakNet::SocketDescriptor socket(0, "127.0.0.1");
    if (peer->Startup(1, &socket, 1) != RakNet::CRABNET_STARTED) return finish(2);
    std::string hash(Version::getCommitHash());
    hash.erase(std::remove(hash.begin(), hash.end(), '\r'), hash.end());
    const std::string password = std::string(TES3MP_VERSION) + std::to_string(TES3MP_PROTO_VERSION) + hash;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        const auto result = peer->Connect("127.0.0.1", port, password.c_str(), static_cast<int>(password.size()));
        if (result != RakNet::CONNECTION_ATTEMPT_STARTED)
        {
            std::cerr << "MT_CONNECT_START_FAILED attempt=" << attempt + 1
                      << " result=" << static_cast<int>(result) << std::endl;
            return finish(3);
        }
        bool connected = false;
        RakNet::SystemAddress address;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!connected && std::chrono::steady_clock::now() < deadline)
        {
            while (auto* packet = peer->Receive())
            {
                if (packet->length && packet->data[0] == ID_CONNECTION_REQUEST_ACCEPTED)
                {
                    address = packet->systemAddress;
                    connected = true;
                }
                peer->DeallocatePacket(packet);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!connected) return finish(4);
        std::cout << "MT_CONNECTION_ACCEPTED " << attempt + 1 << std::endl;
        peer->CloseConnection(address, true);
        const auto disconnectDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        // CrabNet retains inactive remote entries and reports IS_DISCONNECTED
        // until they are discarded. Both states mean no active connection.
        const auto disconnected = [](RakNet::ConnectionState state) {
            return state == RakNet::IS_DISCONNECTED || state == RakNet::IS_NOT_CONNECTED;
        };
        auto state = peer->GetConnectionState(address);
        while (!disconnected(state) && std::chrono::steady_clock::now() < disconnectDeadline)
        {
            while (auto* packet = peer->Receive()) peer->DeallocatePacket(packet);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            state = peer->GetConnectionState(address);
        }
        if (!disconnected(state))
        {
            std::cerr << "MT_DISCONNECT_TIMEOUT state=" << static_cast<int>(state) << std::endl;
            return finish(5);
        }
        std::cout << "MT_CONNECTION_CLOSED " << attempt + 1
                  << " state=" << static_cast<int>(state) << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    return finish(0);
}
