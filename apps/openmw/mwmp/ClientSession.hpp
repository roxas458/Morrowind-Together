#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/openmw-mp/PlayerInventory.hpp>
#include <components/openmw-mp/PlayerStatistics.hpp>
#include <map>

namespace mwmp
{
    using ClientManifest = std::vector<std::pair<std::string, std::uint32_t>>;
    std::uint32_t clientFileChecksum(const std::filesystem::path& path);

    // Transport and application bootstrap only. Owns the peer until engine exit.
    class ClientSession
    {
    public:
        ClientSession();
        ~ClientSession();
        ClientSession(const ClientSession&) = delete;
        ClientSession& operator=(const ClientSession&) = delete;
        int connect(unsigned short port, const ClientManifest& manifest, const std::string& name);
        bool poll();
        bool publishSnapshot(const std::string& cell, const std::array<float, 3>& position,
                             const std::array<float, 3>& rotation, const PlayerAppearance& appearance = {}, const PlayerMotion& motion = {});
        bool publishStatistics(const StatisticsValues& values);
        const PlayerStatistics& acknowledgedStatistics() const;
        const std::map<RemotePlayerId, PlayerStatistics>& remoteStatistics() const;
        bool publishInventory(const InventoryItems& items);
        const PlayerInventory& acknowledgedInventory() const;
        const std::map<RemotePlayerId, PlayerInventory>& remoteInventories() const;
        const std::map<RemotePlayerId, PlayerSnapshot>& remoteSnapshots() const;
        void disconnect();
    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };

    int runClientConnectionCheck(int argc, char** argv);
}
