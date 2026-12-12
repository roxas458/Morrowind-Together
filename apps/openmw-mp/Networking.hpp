#ifndef OPENMW_NETWORKING_HPP
#define OPENMW_NETWORKING_HPP

#include <components/openmw-mp/Controllers/SystemPacketController.hpp>
#include <components/openmw-mp/Controllers/PlayerPacketController.hpp>
#include <components/openmw-mp/Controllers/ActorPacketController.hpp>
#include <components/openmw-mp/Controllers/ObjectPacketController.hpp>
#include <components/openmw-mp/Controllers/WorldstatePacketController.hpp>
#include <components/openmw-mp/Packets/PacketPreInit.hpp>
#include "Player.hpp"
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
#include <components/openmw-mp/Packets/Player/PlayerInventory.hpp>
#include <components/openmw-mp/Packets/Player/PlayerJournal.hpp>
#include <components/openmw-mp/Packets/Player/QuestAuthority.hpp>
#include <components/openmw-mp/Packets/Worldstate/WorldSync.hpp>
#include <components/openmw-mp/Packets/Worldstate/RegionalWeather.hpp>
#include <components/openmw-mp/Packets/Worldstate/GlobalSync.hpp>
#include <components/openmw-mp/Packets/Worldstate/CellProgress.hpp>
#include <components/openmw-mp/WorldStorage.hpp>
#include <components/openmw-mp/Packets/Object/ContainerTransfer.hpp>
#include <components/openmw-mp/Packets/Worldstate/WorldRecovery.hpp>
#include <set>
#include <components/openmw-mp/Packets/Player/DialogueSession.hpp>
#include <components/openmw-mp/Packets/Player/PlayerStatistics.hpp>
#include <components/openmw-mp/Packets/Player/PlayerInteraction.hpp>
#include <components/openmw-mp/Packets/Actor/NpcSnapshot.hpp>
#include <components/openmw-mp/Packets/Actor/NpcCombatClaim.hpp>
#include <components/openmw-mp/Packets/Object/ObjectSnapshot.hpp>
#include <chrono>
#include <functional>
#include <map>

class MasterClient;
namespace  mwmp
{
    class Networking
    {
    public:
        Networking(RakNet::RakPeerInterface *peer);
        ~Networking();

        void newPlayer(RakNet::RakNetGUID guid);
        void disconnectPlayer(RakNet::RakNetGUID guid);
        void kickPlayer(RakNet::RakNetGUID guid, bool sendNotification = true);
        
        void banAddress(const char *ipAddress);
        void unbanAddress(const char *ipAddress);
        RakNet::SystemAddress getSystemAddress(RakNet::RakNetGUID guid);

        void processSystemPacket(RakNet::Packet *packet);
        void processPlayerPacket(RakNet::Packet *packet);
        void processActorPacket(RakNet::Packet *packet);
        void processObjectPacket(RakNet::Packet *packet);
        void processWorldstatePacket(RakNet::Packet *packet);
        void update(RakNet::Packet *packet, RakNet::BitStream &bsIn);

        unsigned short numberOfConnections() const;
        unsigned int maxConnections() const;
        int getAvgPing(RakNet::AddressOrGUID) const;
        unsigned short getPort() const;

        int mainLoop(bool headless = false, const std::function<void()>& discoveryTick = {});

        void stopServer(int code);

        SystemPacketController *getSystemPacketController() const;
        PlayerPacketController *getPlayerPacketController() const;
        ActorPacketController *getActorPacketController() const;
        ObjectPacketController *getObjectPacketController() const;
        WorldstatePacketController *getWorldstatePacketController() const;

        BaseActorList *getReceivedActorList();
        BaseObjectList *getReceivedObjectList();
        BaseWorldstate *getReceivedWorldstate();

        int getCurrentMpNum();
        void setCurrentMpNum(int value);
        int incrementMpNum();

        bool getDataFileEnforcementState();
        void setDataFileEnforcementState(bool state);

        bool getScriptErrorIgnoringState();
        void setScriptErrorIgnoringState(bool state);

        MasterClient *getMasterClient();
        void InitQuery(std::string queryAddr, unsigned short queryPort);
        void setServerPassword(std::string passw) noexcept;
        bool isPassworded() const;

        static const Networking &get();
        static Networking *getPtr();

        void postInit();
        void configureWorldStorage(const std::filesystem::path& path, const std::string& identity, bool initializeEmpty = false,
            bool allowRollback = false);

        PacketPreInit::PluginContainer &getSamples();
    private:
        bool preInit(RakNet::Packet *packet, RakNet::BitStream &bsIn);
        void processPreviewSnapshot(RakNet::Packet* packet);
        void removePreviewSnapshot(RakNet::RakNetGUID guid);
        void processPreviewInventory(RakNet::Packet* packet);
        void processPreviewJournal(RakNet::Packet* packet);
        void refreshQuestAuthority();
        void sendQuestAuthority(RakNet::RakNetGUID target);
        QuestAuthorityRegistry questAuthority;
        WorldRegistry sharedWorld;
        RegionalWeatherRegistry regionalWeather;
        GlobalRegistry sharedGlobals;
        CellProgressRegistry cellProgress;
        std::filesystem::path worldStoragePath;
        std::string worldStorageIdentity;
        bool worldStorageDirty = false;
        bool worldRecovered = false;
        // Replay acknowledgements belong to this authenticated transport session.
        std::map<RakNet::RakNetGUID, WorldReplay> pendingWorldReplay;
        std::set<RakNet::RakNetGUID> acknowledgedWorldReplay;
        std::map<RakNet::RakNetGUID, std::uint32_t> worldSequences, weatherSequences;
        std::map<RakNet::RakNetGUID, std::chrono::steady_clock::time_point> authorityConflictAt;
        void reportAuthorityConflict(RakNet::RakNetGUID guid, const char* reason);
        bool authorityParticipant(RakNet::RakNetGUID guid, std::chrono::steady_clock::time_point now) const;
        void processWorldReplayAck(RakNet::Packet* packet);
        void reconcileWorldAuthority(std::chrono::steady_clock::time_point now);
        std::set<PlayerCell> recoveredCells;
        std::chrono::steady_clock::time_point nextWorldStorageSave{};
        bool flushWorldStorage();
        void sendCellProgress(RakNet::RakNetGUID target, const CellProgress& value);
        void broadcastCellProgress(const CellProgress& value);
        void processGlobalProposal(RakNet::Packet* packet);
        void sendGlobals(RakNet::RakNetGUID target);
        void broadcastGlobals();
        void processRegionWeather(RakNet::Packet* packet);
        void sendRegionWeather(RakNet::RakNetGUID target, const RegionWeatherState& value);
        void broadcastRegionWeather(const RegionWeatherState& value);
        void processWorldProposal(RakNet::Packet* packet);
        void sendSharedWorld(RakNet::RakNetGUID target);
        void broadcastSharedWorld();
        std::chrono::steady_clock::time_point nextQuestAuthorityRefresh{};
        void processDialogueSession(RakNet::Packet* packet);
        void processPreviewStatistics(RakNet::Packet* packet);
        void processPreviewChat(RakNet::Packet* packet);
        void processNpcSnapshot(RakNet::Packet* packet);
        void processNpcCombatRequest(RakNet::Packet* packet);
        void processNpcCombatAck(RakNet::Packet* packet);
        void processObjectSnapshot(RakNet::Packet* packet);
        void processDoorRequest(RakNet::Packet* packet);
        void processContainerTransfer(RakNet::Packet* packet);
        bool commitContainerTransfer(const ContainerTransfer& request, RakNet::RakNetGUID sender,
            std::chrono::steady_clock::time_point now);
        std::map<RemotePlayerId, TransferReceipt> transferReceipts;
        std::map<PlayerCell, std::set<ObjectKey>> transferredContainers;
        void expireObjectAuthority(std::chrono::steady_clock::time_point now);
        void releaseObjectAuthority(RakNet::RakNetGUID owner, const PlayerCell& cell, std::uint32_t sequence);
        void expireNpcAuthority(std::chrono::steady_clock::time_point now);
        struct NpcEntry { NpcBatch value; std::chrono::steady_clock::time_point received; };
        std::map<std::pair<RakNet::RakNetGUID, PlayerCell>, NpcEntry> previewNpcs;
        std::map<RakNet::RakNetGUID, std::uint32_t> previewNpcSequences;
        std::map<RakNet::RakNetGUID, std::pair<std::uint32_t, std::chrono::steady_clock::time_point>> npcCombatRequests;
        struct CombatHandoff
        {
            RakNet::RakNetGUID owner;
            NpcCombatClaim claim;
            NpcBatch offered;
            std::chrono::steady_clock::time_point received;
            bool confirmed = false;
        };
        std::map<PlayerCell, CombatHandoff> npcCombatHandoffs;
        std::map<RakNet::RakNetGUID, std::chrono::steady_clock::time_point> npcConflictAt;
        struct ObjectEntry { ObjectBatch value; std::chrono::steady_clock::time_point received; };
        std::map<std::pair<RakNet::RakNetGUID, PlayerCell>, ObjectEntry> previewObjects;
        std::map<RakNet::RakNetGUID, std::uint32_t> previewObjectSequences;
        std::map<RakNet::RakNetGUID, std::chrono::steady_clock::time_point> objectConflictAt;
        std::map<RakNet::RakNetGUID, std::pair<std::uint32_t, std::chrono::steady_clock::time_point>> doorRequests;
        struct ChatEntry { std::uint32_t sequence = 0; std::chrono::steady_clock::time_point received; };
        std::map<RakNet::RakNetGUID, ChatEntry> previewChat;
        struct StatisticsEntry { PlayerStatistics value; std::chrono::steady_clock::time_point received; };
        std::map<RakNet::RakNetGUID, StatisticsEntry> previewStatistics;
        struct InventoryEntry { PlayerInventory value; std::chrono::steady_clock::time_point received; };
        std::map<RakNet::RakNetGUID, InventoryEntry> previewInventories;
        struct JournalEntry { PlayerJournal value; std::chrono::steady_clock::time_point received; };
        std::map<RakNet::RakNetGUID, JournalEntry> previewJournals;
        struct DialogueEntry { DialogueSession value; std::chrono::steady_clock::time_point received; };
        std::map<RakNet::RakNetGUID, DialogueEntry> previewDialogues;
        struct SnapshotEntry { PlayerSnapshot value; std::chrono::steady_clock::time_point received; };
        std::map<RakNet::RakNetGUID, SnapshotEntry> previewPlayers;
        std::string serverPassword;
        static Networking *sThis;

        RakNet::RakPeerInterface *peer;
        RakNet::BitStream bsOut;
        TPlayers *players;
        MasterClient *mclient;

        BaseSystem baseSystem;
        BaseActorList baseActorList;
        BaseObjectList baseObjectList;
        BaseWorldstate baseWorldstate;

        SystemPacketController *systemPacketController;
        PlayerPacketController *playerPacketController;
        ActorPacketController *actorPacketController;
        ObjectPacketController *objectPacketController;
        WorldstatePacketController *worldstatePacketController;

        bool running;
        int exitCode;
        PacketPreInit::PluginContainer samples;
    };
}


#endif //OPENMW_NETWORKING_HPP
