#pragma once
#include <boost/asio.hpp>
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
        using Udp = boost::asio::ip::udp;
        using Clock = std::chrono::steady_clock;
        boost::asio::io_context io;
        Udp::socket socket{io};
        Udp::endpoint master;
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
            if (!validServerAddress(address) || gamePort >= 65535)
                throw std::runtime_error("Discovery requires a specific IPv4 and game port below 65535");
            if (!masterAddress.empty())
            {
                if (!validServerAddress(masterAddress) || masterPort < 1 || masterPort > 65535)
                    throw std::runtime_error("Invalid private registry endpoint");
                master = Udp::endpoint(boost::asio::ip::make_address_v4(masterAddress), static_cast<unsigned short>(masterPort));
            }
            socket.open(Udp::v4());
            socket.bind(Udp::endpoint(boost::asio::ip::make_address_v4(address), static_cast<unsigned short>(gamePort + 1)));
            socket.non_blocking(true);
        }
        void tick(unsigned players)
        {
            boost::system::error_code ec;
            const auto now = Clock::now();
            if (master.port() && now >= nextRegistration)
            {
                const auto msg = "MTB1\tREGISTER\t" + std::to_string(port);
                socket.send_to(boost::asio::buffer(msg), master, 0, ec);
                nextRegistration = now + std::chrono::seconds(3);
            }
            // Bound discovery work independently of the gameplay packet budget.
            for (int i = 0; i < 8; ++i)
            {
                std::array<char, 128> buffer{};
                Udp::endpoint from;
                const auto size = socket.receive_from(boost::asio::buffer(buffer), from, 0, ec);
                if (ec) break;
                const std::string request(buffer.data(), size);
                const std::string prefix = "MTB1\tPING\t";
                if (request.size() != prefix.size() + 16 || request.compare(0, prefix.size(), prefix) != 0) continue;
                const auto nonce = request.substr(prefix.size());
                if (nonce.find_first_not_of("0123456789abcdef") != std::string::npos) continue;
                const auto response = "MTB1\tPONG\t" + nonce + "\t" + std::to_string(port)
                    + "\t" + std::to_string(std::min(players, capacity)) + "\t" + std::to_string(capacity)
                    + "\t" + std::to_string(TES3MP_PROTO_VERSION) + "\t0.9.9.2\t" + commit
                    + "\t" + profile + "\t" + (passworded ? "1" : "0") + "\t" + name;
                socket.send_to(boost::asio::buffer(response), from, 0, ec);
            }
        }
    };
}
