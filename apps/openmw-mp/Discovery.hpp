#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <array>
#include <chrono>
#include <string>
#include <stdexcept>
#include <algorithm>
#include <components/openmw-mp/ServerAddress.hpp>
#include <components/openmw-mp/Version.hpp>

namespace mwmp
{
    // Private discovery only. No gameplay messages, no player names, no world writes.
    class Discovery
    {
        using Clock = std::chrono::steady_clock;
#ifdef _WIN32
        using Socket = SOCKET;
        using AddressLength = int;
        static constexpr Socket invalidSocket = INVALID_SOCKET;
#else
        using Socket = int;
        using AddressLength = socklen_t;
        static constexpr Socket invalidSocket = -1;
#endif
        // RAII also closes partially initialized sockets if construction fails.
        struct DatagramSocket
        {
            Socket handle = invalidSocket;
#ifdef _WIN32
            bool started = false;
#endif
            ~DatagramSocket()
            {
#ifdef _WIN32
                if (handle != invalidSocket) closesocket(handle);
                if (started) WSACleanup();
#else
                if (handle != invalidSocket) ::close(handle);
#endif
            }
            DatagramSocket() = default;
            DatagramSocket(const DatagramSocket&) = delete;
            DatagramSocket& operator=(const DatagramSocket&) = delete;
            void open(const sockaddr_in& endpoint)
            {
#ifdef _WIN32
                WSADATA data{};
                if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
                    throw std::runtime_error("Cannot initialize Winsock");
                started = true;
#endif
                handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
                if (handle == invalidSocket)
                    throw std::runtime_error("Cannot create discovery socket");
                if (::bind(handle, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) != 0)
                    throw std::runtime_error("Cannot bind discovery socket");
#ifdef _WIN32
                u_long mode = 1;
                if (ioctlsocket(handle, FIONBIO, &mode) != 0)
#else
                const int flags = fcntl(handle, F_GETFL, 0);
                if (flags == -1 || fcntl(handle, F_SETFL, flags | O_NONBLOCK) == -1)
#endif
                    throw std::runtime_error("Cannot configure nonblocking discovery socket");
            }
            void send(const std::string& data, const sockaddr_in& destination) const
            {
                ::sendto(handle, data.data(), static_cast<int>(data.size()), 0,
                    reinterpret_cast<const sockaddr*>(&destination), sizeof(destination));
            }
        };
        DatagramSocket socket;
        sockaddr_in master{};
        static sockaddr_in endpoint(const std::string& address, unsigned port)
        {
            sockaddr_in result{};
            result.sin_family = AF_INET;
            result.sin_port = htons(static_cast<unsigned short>(port));
            // Address validated by validServerAddress before conversion.
            if (inet_pton(AF_INET, address.c_str(), &result.sin_addr) != 1)
                throw std::runtime_error("Invalid discovery IPv4");
            return result;
        }
        std::string commit, profile, name;
        unsigned port, capacity;
        bool passworded;
        Clock::time_point nextRegistration{};
        static std::string clean(std::string value, std::size_t limit)
        {
            value.resize(std::min(value.size(), limit));
            for (char& c : value)
                if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = '_';
            return value;
        }
    public:
        Discovery(const std::string& address, unsigned gamePort, unsigned maxPlayers,
            const std::string& serverName, const std::string& build, const std::string& content,
            bool password, const std::string& masterAddress, unsigned masterPort)
            : commit(clean(build, 64)), profile(clean(content, 80)), name(clean(serverName, 100)),
              port(gamePort), capacity(maxPlayers), passworded(password)
        {
            if (!validServerAddress(address) || gamePort == 0 || gamePort >= 65535)
                throw std::runtime_error("Discovery requires a specific IPv4 and game port below 65535");
            if (!masterAddress.empty())
            {
                if (!validServerAddress(masterAddress) || masterPort < 1 || masterPort > 65535)
                    throw std::runtime_error("Invalid private registry endpoint");
            }
            socket.open(endpoint(address, gamePort + 1));
            if (!masterAddress.empty())
                master = endpoint(masterAddress, masterPort);
        }
        template<class Requirements>
        void tick(unsigned players, const Requirements& requirements, bool enforced)
        {
            const auto now = Clock::now();
            if (master.sin_port != 0 && now >= nextRegistration)
            {
                const auto msg = "MTB1\tREGISTER\t" + std::to_string(port);
                socket.send(msg, master);
                nextRegistration = now + std::chrono::seconds(3);
            }
            // Bound discovery work independently of the gameplay packet budget.
            for (int i = 0; i < 8; ++i)
            {
                std::array<char, 128> buffer{};
                sockaddr_in from{};
                AddressLength fromLength = sizeof(from);
                const auto size = ::recvfrom(socket.handle, buffer.data(), static_cast<int>(buffer.size()), 0,
                    reinterpret_cast<sockaddr*>(&from), &fromLength);
                if (size < 0) break;
                if (from.sin_family != AF_INET || static_cast<std::size_t>(size) >= buffer.size()) continue;
                const std::string request(buffer.data(), static_cast<std::size_t>(size));
                // Separate bounded read-only query; gameplay pre-init remains authoritative.
                const std::string modPrefix = "MTB1\tMODS\t";
                if (request.compare(0, modPrefix.size(), modPrefix) == 0)
                {
                    const auto tail = request.substr(modPrefix.size());
                    if (tail.size() < 18 || tail.size() > 21 || tail[16] != '\t') continue;
                    const auto nonce = tail.substr(0,16);
                    const auto indexText = tail.substr(17);
                    if (nonce.find_first_not_of("0123456789abcdef") != std::string::npos
                        || indexText.find_first_not_of("0123456789") != std::string::npos) continue;
                    unsigned index = 0;
                    for (char c : indexText) index = index * 10 + static_cast<unsigned>(c - '0');
                    if (requirements.size() > 1000 || (requirements.empty() ? index != 0 : index >= requirements.size())) continue;
                    std::string reply = "MTB1\tMOD\t" + nonce + "\t" + std::to_string(requirements.size())
                        + "\t" + std::to_string(index) + "\t" + std::to_string(TES3MP_PROTO_VERSION)
                        + "\t" + commit + "\t" + (enforced ? "1" : "0");
                    if (!requirements.empty())
                    {
                        const auto& entry = requirements[index];
                        if (entry.first.empty() || entry.first.size() > 256 || entry.second.size() > 50
                            || clean(entry.first,256) != entry.first) continue;
                        reply += "\t" + entry.first + "\t";
                        for (const auto hash : entry.second)
                        {
                            if (reply.back() != '\t') reply += ",";
                            reply += std::to_string(hash);
                        }
                    }
                    else reply += "\t\t";
                    if (reply.size() <= 1200) socket.send(reply,from);
                    continue;
                }
                const std::string prefix = "MTB1\tPING\t";
                if (request.size() != prefix.size() + 16 || request.compare(0, prefix.size(), prefix) != 0) continue;
                const auto nonce = request.substr(prefix.size());
                if (nonce.find_first_not_of("0123456789abcdef") != std::string::npos) continue;
                const auto response = "MTB1\tPONG\t" + nonce + "\t" + std::to_string(port)
                    + "\t" + std::to_string(std::min(players, capacity)) + "\t" + std::to_string(capacity)
                    + "\t" + std::to_string(TES3MP_PROTO_VERSION) + "\t1.0.0-rc2.10\t" + commit
                    + "\t" + profile + "\t" + (passworded ? "1" : "0") + "\t" + name;
                socket.send(response, from);
            }
        }
    };
}
