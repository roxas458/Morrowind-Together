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
        if (peer->Connect("127.0.0.1", port, password.c_str(), static_cast<int>(password.size()))
                != RakNet::CONNECTION_ATTEMPT_STARTED)
            return finish(3);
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
        while (peer->GetConnectionState(address) != RakNet::IS_NOT_CONNECTED
               && std::chrono::steady_clock::now() < disconnectDeadline)
        {
            while (auto* packet = peer->Receive()) peer->DeallocatePacket(packet);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (peer->GetConnectionState(address) != RakNet::IS_NOT_CONNECTED)
            return finish(5);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    return finish(0);
}
