#include "ClientSession.hpp"
#include <components/openmw-mp/Packets/Object/ContainerTransfer.hpp>
#include <components/openmw-mp/GameplayCompatibility.hpp>
#include <components/openmw-mp/RuntimeSelection.hpp>
#include <components/openmw-mp/RuntimeBudget.hpp>
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include <components/openmw-mp/PlayerSnapshotTraffic.hpp>
#include <components/openmw-mp/Packets/Player/PlayerSnapshot.hpp>
#include <components/openmw-mp/Packets/Player/PlayerInventory.hpp>
#include <components/openmw-mp/Packets/Player/PlayerJournal.hpp>
#include <components/openmw-mp/Packets/Player/QuestAuthority.hpp>
#include <components/openmw-mp/Packets/Worldstate/WorldSync.hpp>
#include <components/openmw-mp/Packets/Worldstate/RegionalWeather.hpp>
#include <components/openmw-mp/Packets/Worldstate/GlobalSync.hpp>
#include <components/openmw-mp/Packets/Worldstate/CellProgress.hpp>
#include <components/openmw-mp/Packets/Worldstate/WorldRecovery.hpp>
#include <components/openmw-mp/WorldTimeSync.hpp>
#include <components/openmw-mp/Packets/Player/DialogueSession.hpp>
#include <components/openmw-mp/JournalBinding.hpp>
#include <components/openmw-mp/QuestStageSync.hpp>
#include <components/openmw-mp/QuestRewardSync.hpp>
#include <components/openmw-mp/Packets/Player/PlayerStatistics.hpp>
#include <components/openmw-mp/Packets/Player/PlayerInteraction.hpp>
#include <components/openmw-mp/Packets/Actor/NpcSnapshot.hpp>
#include <components/openmw-mp/Packets/Actor/NpcCombatClaim.hpp>
#include <components/openmw-mp/Packets/Object/ObjectSnapshot.hpp>
#include <components/openmw-mp/GroundItemSync.hpp>
#include <components/openmw-mp/ObjectActivation.hpp>
#include <components/openmw-mp/ObjectTransform.hpp>
#include <components/openmw-mp/ObjectLifecycle.hpp>
#include <components/openmw-mp/Packets/Object/ObjectAuthority.hpp>
#include <components/openmw-mp/ObjectStability.hpp>
#include <components/openmw-mp/NpcTransform.hpp>
#include <components/openmw-mp/NpcPoseTimeline.hpp>
#include <components/openmw-mp/RemoteActorDirectory.hpp>
#include <components/openmw-mp/NpcLifecycle.hpp>
#include <components/openmw-mp/NpcStability.hpp>
#include <set>
#include <limits>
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
    QuestAuthoritySnapshot questAuthority;
    SharedWorld world;
    GlobalCheckpoint globals;
    CellProgressMap progress;
    bool replayReady = false, recoveredWorld = false;
    GlobalProposal sentGlobals;
    std::chrono::steady_clock::time_point lastGlobalsSend{};
    RegionalWeather weather;
    RegionWeatherProposal sentWeather;
    std::chrono::steady_clock::time_point lastWeatherSend{};
    WorldProposal sentWorld;
    std::chrono::steady_clock::time_point lastWorldSend{};
    std::uint32_t sequence = 0;
    PlayerSnapshot lastPlayerSnapshot;
    std::chrono::steady_clock::time_point lastPlayerSnapshotSend{};
    std::uint64_t playerSnapshotsSuppressed = 0;
    std::uint32_t npcSequence = 0, objectSequence = 0, doorSequence = 0;
    struct QueuedDoorRequest { RemotePlayerId sender; ObjectBatch batch; std::chrono::steady_clock::time_point received; };
    std::vector<QueuedDoorRequest> doorRequests;
    std::map<RemotePlayerId, std::uint32_t> doorRequestWatermarks;
    std::uint32_t combatClaimSequence = 0;
    std::optional<NpcCombatClaim> pendingCombatClaim;
    DeferredNpcHit pendingCombatHit;
    std::optional<CombatGrant> combatGrant, awaitingCombatConfirmation;
    std::map<PlayerCell, std::uint32_t> provisionalNpcSeeds;
    std::chrono::steady_clock::time_point lastCombatClaim{};
    std::map<NpcOwnerCell, ObjectBatch> objects;
    ObjectBindingSummary objectBinding;
    unsigned doorsChanged = 0, containersChanged = 0, objectTransformsChanged = 0;
    std::array<unsigned, 4> objectLifecycle{};
    std::map<NpcOwnerCell, std::chrono::steady_clock::time_point> objectReceived;
    std::map<RemotePlayerId, std::uint32_t> objectWatermarks;
    std::map<std::uint32_t, std::pair<PlayerCell, std::chrono::steady_clock::time_point>> objectSentAt;
    std::map<PlayerCell, std::chrono::steady_clock::time_point> objectGrantedAt;
    unsigned objectReleases = 0, objectExpired = 0, objectSuppressed = 0;
    void pruneObjectOwner(RemotePlayerId owner, const PlayerCell& center)
    {
        std::erase_if(objects, [&](const auto& entry) {
            if (entry.first.first != owner || npcCellInScope(center, entry.first.second)) return false;
            objectReceived.erase(entry.first); return true;
        });
    }
    PlayerCell publishedCell;
    std::map<NpcOwnerCell, NpcBatch> npcs;
    NpcBindingSummary npcBinding;
    unsigned npcApplied = 0, npcExpired = 0, npcSuppressed = 0;
    struct SentNpc { NpcBatch value; std::chrono::steady_clock::time_point sent; };
    std::map<PlayerCell, SentNpc> npcSent;
    std::map<NpcOwnerCell, std::chrono::steady_clock::time_point> npcReceived;
    void pruneNpcOwner(RemotePlayerId owner, const PlayerCell& center)
    {
        for (auto it = npcs.begin(); it != npcs.end();)
            if (it->first.first == owner && !npcCellInScope(center, it->first.second))
            {
                npcReceived.erase(it->first);
                it = npcs.erase(it);
            }
            else ++it;
    }
    std::map<RemotePlayerId, PlayerSnapshot> remote;
    std::map<RemotePlayerId, std::chrono::steady_clock::time_point> remoteReceived;
    std::map<RemotePlayerId, PlayerInventory> inventories;
    std::map<RemotePlayerId, PlayerJournal> journals;
    std::map<RemotePlayerId, std::chrono::steady_clock::time_point> journalReceived;
    std::map<RemotePlayerId, DialogueSession> dialogues;
    std::map<RemotePlayerId, std::chrono::steady_clock::time_point> dialogueReceived;
    DialogueSession sentDialogue, acceptedDialogue;
    DialogueRequests dialogueRequests;
    std::chrono::steady_clock::time_point lastDialogueSend{}, dialogueGrantedAt{};
    PlayerJournal sentJournal, acceptedJournal;
    std::chrono::steady_clock::time_point lastJournalSend{};
    PlayerInventory sentInventory, acceptedInventory;
    std::uint32_t transferSequence = 0;
    std::optional<PendingTransfer> transfer;
    std::chrono::steady_clock::time_point lastTransferQuery{};
    std::map<RemotePlayerId, PlayerStatistics> statistics;
    PlayerStatistics sentStatistics, acceptedStatistics;
    std::map<RemotePlayerId, PlayerIdentity> roster;
    std::map<RemotePlayerId, std::uint32_t> chatSequences;
    std::set<RemotePlayerId> muted;
    std::vector<InteractionEvent> events;
    std::uint32_t chatSequence = 0;
    std::chrono::steady_clock::time_point lastChatSend{};
    void pushEvent(InteractionEvent event)
    {
        if (events.size() >= 64) events.erase(events.begin());
        events.push_back(std::move(event));
    }
    void clearInteraction()
    {
        roster.clear(); chatSequences.clear(); muted.clear(); events.clear();
        chatSequence = 0; lastChatSend = {};
    }
    std::chrono::steady_clock::time_point lastStatisticsSend{};
    std::chrono::steady_clock::time_point lastInventorySend{};
};

mwmp::ClientSession::ClientSession() : mImpl(std::make_unique<Impl>()) {}
mwmp::ClientSession::~ClientSession() { disconnect(); }

void mwmp::ClientSession::disconnect()
{
    if (mImpl->peer && mImpl->connected)
        mImpl->peer->CloseConnection(mImpl->server, true);
    mImpl->connected = false;
    mImpl->remote.clear(); mImpl->remoteReceived.clear();
    mImpl->sequence = 0;
    mImpl->lastPlayerSnapshot = {};
    mImpl->lastPlayerSnapshotSend = {};
    mImpl->playerSnapshotsSuppressed = 0;
    mImpl->npcSequence = 0;
    mImpl->doorSequence = 0;
    mImpl->doorRequests.clear();
    mImpl->doorRequestWatermarks.clear();
    mImpl->combatClaimSequence = 0;
    mImpl->pendingCombatClaim.reset(); mImpl->combatGrant.reset();
    mImpl->awaitingCombatConfirmation.reset(); mImpl->provisionalNpcSeeds.clear();
    mImpl->pendingCombatHit = {};
    mImpl->lastCombatClaim = {};
    mImpl->objectSequence = 0;
    mImpl->objects.clear(); mImpl->objectReceived.clear();
    mImpl->objectWatermarks.clear(); mImpl->objectSentAt.clear(); mImpl->objectGrantedAt.clear();
    mImpl->objectReleases = mImpl->objectExpired = mImpl->objectSuppressed = 0;
    mImpl->objectBinding = {};
    mImpl->doorsChanged = mImpl->containersChanged = mImpl->objectTransformsChanged = 0;
    mImpl->objectLifecycle = {};
    mImpl->publishedCell = {};
    mImpl->npcs.clear();
    mImpl->npcBinding = {};
    mImpl->npcApplied = 0;
    mImpl->npcExpired = mImpl->npcSuppressed = 0;
    mImpl->npcSent.clear();
    mImpl->npcReceived.clear();
    mImpl->inventories.clear();
    mImpl->questAuthority = {};
    mImpl->world = {}; mImpl->sentWorld = {}; mImpl->lastWorldSend = {};
    mImpl->globals = {}; mImpl->sentGlobals = {}; mImpl->lastGlobalsSend = {};
    mImpl->progress.clear(); mImpl->replayReady = mImpl->recoveredWorld = false;
    mImpl->weather.clear(); mImpl->sentWeather = {}; mImpl->lastWeatherSend = {};
    mImpl->journalReceived.clear();
    mImpl->journals.clear(); mImpl->sentJournal = {}; mImpl->acceptedJournal = {}; mImpl->lastJournalSend = {};
    mImpl->dialogues.clear(); mImpl->dialogueReceived.clear(); mImpl->sentDialogue = {}; mImpl->acceptedDialogue = {}; mImpl->lastDialogueSend = {}; mImpl->dialogueGrantedAt = {};
    mImpl->dialogueRequests.clear();
    mImpl->sentInventory = {};
    mImpl->acceptedInventory = {};
    mImpl->lastInventorySend = {};
    mImpl->statistics.clear();
    mImpl->sentStatistics = {};
    mImpl->acceptedStatistics = {};
    mImpl->lastStatisticsSend = {};
    mImpl->clearInteraction();
    mImpl->peer.reset();
}

int mwmp::ClientSession::connect(unsigned short port, const ClientManifest& manifest, const std::string& name,
    const std::string& address)
{
    // Never discard an unresolved reservation by switching endpoints or profiles.
    if (mImpl->transfer && (manifest != mLastManifest || name != mLastName
        || port != mLastPort || address != mLastAddress))
    {
        std::cerr << "MT_CONTAINER_TRANSFER_UNRESOLVED different session refused" << std::endl;
        return 1;
    }
    disconnect();
    try
    {
        int result = connectImpl(port, manifest, name, address);
        // Retry only before transport acceptance. Use a fresh peer/socket, never
        // replay a rejected manifest or an application handshake.
        if (result == 9)
        {
            disconnect();
            std::cerr << "MT_CLIENT_TRANSPORT_RETRY\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            result = connectImpl(port, manifest, name, address);
        }
        if (result != 0)
        {
            disconnect();
            return result;
        }
        mLastManifest = manifest;
        mLastName = name;
        mLastPort = port;
        mLastAddress = address;
        ++mSessionGeneration;
        return 0;
    }
    catch (...)
    {
        disconnect();
        throw;
    }
}

std::uint64_t mwmp::ClientSession::sessionGeneration() const { return mSessionGeneration; }

mwmp::SessionUiState mwmp::ClientSession::uiState() const
{
    const bool connected = isConnected();
    return sessionUiState(connected,
        connected && mImpl->roster.contains(mImpl->peer->GetMyGUID().g), worldReplayReady());
}

bool mwmp::ClientSession::isMuted(RemotePlayerId id) const
{
    return mImpl->muted.contains(id);
}

bool mwmp::ClientSession::canReconnect() const
{
    return !isConnected() && mLastPort != 0;
}

bool mwmp::ClientSession::isConnected() const
{
    return mImpl->connected && static_cast<bool>(mImpl->peer);
}

int mwmp::ClientSession::reconnect()
{
    if (isConnected() || !mLastPort) return 1;
    const auto manifest = mLastManifest;
    const auto name = mLastName;
    const auto address = mLastAddress;
    return connect(mLastPort, manifest, name, address);
}

int mwmp::ClientSession::connectImpl(unsigned short port, const ClientManifest& manifest, const std::string& name,
    const std::string& address)
{
    if (!validServerAddress(address) || !port || manifest.empty() || manifest.size() > 1000 || name.empty() || name.size() > 32)
        return 1;
    PacketPreInit::PluginContainer files;
    for (const auto& [file, crc] : manifest)
    {
        if (file.empty() || file.size() > 256) return 1;
        files.emplace_back(file, PacketPreInit::HashList{crc});
    }
    auto& peer = mImpl->peer;
    peer.reset(RakNet::RakPeerInterface::GetInstance());
    RakNet::SocketDescriptor socket(0, address.starts_with("127.") ? "127.0.0.1" : "0.0.0.0");
    if (peer->Startup(1, &socket, 1) != RakNet::CRABNET_STARTED) return 2;
    std::string hash(Version::getCommitHash());
    hash.erase(std::remove(hash.begin(), hash.end(), '\r'), hash.end());
    const std::string version = std::string(TES3MP_VERSION) + std::to_string(TES3MP_PROTO_VERSION) + hash;
    std::cout << "MT_CLIENT_ENDPOINT " << address << ":" << port << std::endl;
    if (peer->Connect(address.c_str(), port, version.c_str(), static_cast<int>(version.size()))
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
                return 0; // Handshake sent; own presence and state echoes confirm preview admission.
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::cerr << ("MT_CLIENT_TIMEOUT stage=" + std::to_string(static_cast<int>(stage)) + "\n") << std::flush;
    return stage == Stage::Connecting ? 9 : 8;
}

bool mwmp::ClientSession::publishSnapshot(const PlayerCell& cell, const std::array<float, 3>& position,
                                          const std::array<float, 3>& rotation, const PlayerAppearance& appearance, const PlayerMotion& motion)
{
    if (!mImpl->connected || !mImpl->peer || mImpl->sequence == std::numeric_limits<std::uint32_t>::max()) return false;
    PlayerSnapshot value{mImpl->sequence + 1, cell, position, rotation, appearance, motion};
    const auto now = std::chrono::steady_clock::now();
    if (!validSnapshot(value)) return false;
    if (!playerSnapshotDue(mImpl->lastPlayerSnapshot, value, mImpl->lastPlayerSnapshotSend, now, worldReplayReady()))
    {
        ++mImpl->playerSnapshotsSuppressed;
        return true;
    }
    RakNet::BitStream out;
    if (!writeSnapshot(out, mImpl->peer->GetMyGUID(), value)) return false;
    if (!mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false))
        return false;
    mImpl->sequence = value.sequence;
    mImpl->lastPlayerSnapshot = std::move(value);
    mImpl->lastPlayerSnapshotSend = now;
    if (cell != mImpl->publishedCell)
    {
        mImpl->pendingCombatClaim.reset();
        mImpl->pendingCombatHit = {};
        mImpl->combatGrant.reset();
        mImpl->awaitingCombatConfirmation.reset();
        mImpl->pruneNpcOwner(mImpl->peer->GetMyGUID().g, cell);
        mImpl->pruneObjectOwner(mImpl->peer->GetMyGUID().g, cell);
        std::erase_if(mImpl->objectGrantedAt, [&](const auto& entry) { return !npcCellInScope(cell, entry.first); });
        std::erase_if(mImpl->objectSentAt, [&](const auto& entry) { return !npcCellInScope(cell, entry.second.first); });
        std::erase_if(mImpl->npcSent, [&](const auto& entry) { return !npcCellInScope(cell, entry.first); });
        if (mImpl->publishedCell.kind == CellKind::Unavailable || cell.kind == CellKind::Unavailable)
            mImpl->lastJournalSend = {};
        mImpl->publishedCell = cell;
    }
    return true;
}

std::uint64_t mwmp::ClientSession::playerSnapshotsSuppressed() const
{
    return mImpl->playerSnapshotsSuppressed;
}

bool mwmp::ClientSession::requestDoor(const PlayerCell& cell, ObjectState door)
{
    if (!isConnected() || !worldReplayReady() || !mImpl->sequence
        || mImpl->publishedCell != cell || !hasRemoteObjectAuthority(cell)
        || mImpl->doorSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    if (!ordinaryDoor(door)) return false;
    // The local replica is deliberately marked Idle during angle correction.
    // Use the last authoritative motion, not the lagging local door animation.
    const ObjectState* authoritative = nullptr;
    for (const auto& [key, batch] : mImpl->objects)
    {
        if (isLocalPlayer(key.first) || batch.cell != cell || !isObjectSnapshotFresh(key)) continue;
        const auto found = std::find_if(batch.objects.begin(), batch.objects.end(),
            [&](const auto& candidate) { return sameRequestedDoor(candidate, door); });
        if (found != batch.objects.end()) { authoritative = &*found; break; }
    }
    if (!authoritative) return false;
    door.door.motion = nextDoorMotion(authoritative->door);
    ObjectBatch request{mImpl->doorSequence + 1, cell, {std::move(door)}, false};
    if (!validDoorRequest(request)) return false;
    RakNet::BitStream out;
    if (!writeObjectBatch(out, mImpl->peer->GetMyGUID(), request, 1024, ID_MT_DOOR_REQUEST)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->doorSequence = request.sequence;
    return true;
}

bool mwmp::ClientSession::requestWorldInteraction(const PlayerCell& cell, ObjectState object, WorldInteraction action)
{
    if (!isConnected() || !worldReplayReady() || mImpl->publishedCell != cell || !hasRemoteObjectAuthority(cell)
        || mImpl->doorSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    for (const auto& [key, batch] : mImpl->objects)
    {
        if (isLocalPlayer(key.first) || batch.cell != cell || !isObjectSnapshotFresh(key)) continue;
        const auto found = std::find_if(batch.objects.begin(), batch.objects.end(), [&](const auto& candidate) {
            if (action == WorldInteraction::Activate)
            {
                // The guest has no local owner activation counter. Use the
                // last acknowledged revision, not the guest's zero counter.
                auto observed = object;
                observed.activationRevision = candidate.activationRevision;
                return sameInteractionTarget(candidate, observed, action);
            }
            return sameInteractionTarget(candidate, object, action); });
        if (found == batch.objects.end()) continue;
        object = *found;
        object.container = {};
        ObjectBatch request{mImpl->doorSequence + 1, cell, {std::move(object)}, false, action};
        RakNet::BitStream out;
        if (!validWorldInteraction(request) || !writeObjectBatch(out, mImpl->peer->GetMyGUID(), request, 1024, ID_MT_DOOR_REQUEST)
            || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
        mImpl->doorSequence = request.sequence;
        return true;
    }
    return false;
}

std::vector<mwmp::ObjectBatch> mwmp::ClientSession::takeDoorRequests()
{
    std::vector<ObjectBatch> result;
    const auto now = std::chrono::steady_clock::now();
    for (auto& queued : mImpl->doorRequests)
    {
        const auto remote = mImpl->remote.find(queued.sender);
        if (now < queued.received || now - queued.received >= std::chrono::milliseconds(750)
            || remote == mImpl->remote.end() || !isRemotePlayerFresh(queued.sender)
            || remote->second.cell != queued.batch.cell || !hasLocalObjectAuthority(queued.batch.cell)) continue;
        result.push_back(std::move(queued.batch));
    }
    mImpl->doorRequests.clear();
    return result;
}

bool mwmp::ClientSession::publishObjects(const PlayerCell& cell, const std::vector<ObjectState>& objects, bool complete, bool suppressUnchanged)
{
    if (!isConnected() || !mImpl->sequence || !npcCellInScope(mImpl->publishedCell, cell)
        || mImpl->objectSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    if (!worldReplayReady()) return false;
    ObjectBatch batch{mImpl->objectSequence + 1, cell, objects, complete};
    if (!validObjectBatch(batch)) return false;
    const auto now = std::chrono::steady_clock::now();
    if (suppressUnchanged && hasLocalObjectAuthority(cell))
    {
        const auto own = mImpl->objects.find({mImpl->peer->GetMyGUID().g, cell});
        const auto grant = mImpl->objectGrantedAt.find(cell);
        if (own != mImpl->objects.end() && grant != mImpl->objectGrantedAt.end()
            && !objectBatchDue(own->second, batch, grant->second, now))
        {
            ++mImpl->objectSuppressed;
            return false;
        }
    }
    RakNet::BitStream out;
    if (!writeObjectBatch(out, mImpl->peer->GetMyGUID(), batch)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->objectSequence = batch.sequence;
    mImpl->objectSentAt.emplace(batch.sequence, std::make_pair(cell, now));
    return true;
}

const std::map<mwmp::NpcOwnerCell, mwmp::ObjectBatch>& mwmp::ClientSession::objectSnapshots() const
{ return mImpl->objects; }

bool mwmp::ClientSession::isObjectSnapshotFresh(const NpcOwnerCell& key) const
{
    const auto it = mImpl->objectReceived.find(key);
    return isConnected() && mImpl->objects.contains(key) && it != mImpl->objectReceived.end()
        && objectLeaseFresh(it->second, std::chrono::steady_clock::now());
}

void mwmp::ClientSession::setObjectBindingSummary(const ObjectBindingSummary& summary)
{ mImpl->objectBinding = summary; }

const mwmp::ObjectBindingSummary& mwmp::ClientSession::objectBindingSummary() const
{ return mImpl->objectBinding; }

void mwmp::ClientSession::setDoorsChanged(unsigned count) { mImpl->doorsChanged = count; }
unsigned mwmp::ClientSession::doorsChanged() const { return mImpl->doorsChanged; }
void mwmp::ClientSession::setContainersChanged(unsigned count) { mImpl->containersChanged = count; }
unsigned mwmp::ClientSession::containersChanged() const { return mImpl->containersChanged; }
void mwmp::ClientSession::setObjectTransformsChanged(unsigned count) { mImpl->objectTransformsChanged = count; }
unsigned mwmp::ClientSession::objectTransformsChanged() const { return mImpl->objectTransformsChanged; }
void mwmp::ClientSession::setObjectLifecycleCounts(unsigned replicas, unsigned spawned, unsigned despawned, unsigned conflicts)
{ mImpl->objectLifecycle = {replicas, spawned, despawned, conflicts}; }
std::array<unsigned, 4> mwmp::ClientSession::objectLifecycleCounts() const { return mImpl->objectLifecycle; }

bool mwmp::ClientSession::hasLocalObjectAuthority(const PlayerCell& cell) const
{
    if (!isConnected() || !npcCellInScope(mImpl->publishedCell, cell)) return false;
    const auto grant = mImpl->objectGrantedAt.find(cell);
    return grant != mImpl->objectGrantedAt.end() && objectLocalGrantFresh(grant->second, std::chrono::steady_clock::now())
        && isObjectSnapshotFresh({mImpl->peer->GetMyGUID().g, cell});
}

unsigned mwmp::ClientSession::objectAuthorityReleases() const { return mImpl->objectReleases; }
unsigned mwmp::ClientSession::objectExpiredCount() const { return mImpl->objectExpired; }
unsigned mwmp::ClientSession::objectSuppressedCount() const { return mImpl->objectSuppressed; }

bool mwmp::ClientSession::hasRemoteObjectAuthority(const PlayerCell& cell) const
{
    const auto now = std::chrono::steady_clock::now();
    for (const auto& [key, stamp] : mImpl->objectReceived)
        if (!isLocalPlayer(key.first) && key.second == cell && objectLeaseFresh(stamp, now)) return true;
    return false;
}

bool mwmp::ClientSession::requestNpcCombat(const PlayerCell& cell, std::int32_t file, std::uint32_t ref,
    const std::string& base, const DeferredNpcHit& hit)
{
    if (!validDeferredNpcHit(hit)) return false;
    if (!isConnected() || !worldReplayReady() || mImpl->publishedCell != cell
        || mImpl->combatClaimSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    const auto now = std::chrono::steady_clock::now();
    if (now - mImpl->lastCombatClaim < std::chrono::milliseconds(500)) return false;
    if (mImpl->awaitingCombatConfirmation || isNpcHandoffPending(cell)
        || (mImpl->pendingCombatClaim && now - mImpl->lastCombatClaim < npcAuthorityTimeout)) return false;
    for (const auto& [key, batch] : mImpl->npcs)
    {
        if (isLocalPlayer(key.first) || key.second != cell || !isNpcSnapshotFresh(key)) continue;
        NpcCombatClaim claim{mImpl->combatClaimSequence + 1, key.first, cell, file, ref, base};
        if (!eligibleCombatHandoff(batch, claim, mImpl->lastPlayerSnapshot)) return false;
        RakNet::BitStream out;
        if (!writeNpcCombatClaim(out, mImpl->peer->GetMyGUID(), claim)
            || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false))
            return false;
        mImpl->combatClaimSequence = claim.sequence;
        mImpl->pendingCombatClaim = std::move(claim);
        mImpl->pendingCombatHit = hit;
        mImpl->lastCombatClaim = now;
        return true;
    }
    return false;
}

std::optional<mwmp::ClientSession::CombatGrant> mwmp::ClientSession::takeNpcCombatGrant()
{
    auto grant = std::move(mImpl->combatGrant);
    mImpl->combatGrant.reset();
    return grant;
}

bool mwmp::ClientSession::confirmNpcCombatGrant(const CombatGrant& grant)
{
    if (grant.confirmed || mImpl->awaitingCombatConfirmation || !isConnected() || !worldReplayReady()
        || mImpl->publishedCell != grant.claim.cell || mImpl->sentStatistics.values.dead
        || std::chrono::steady_clock::now() - mImpl->lastCombatClaim >= npcAuthorityTimeout) return false;
    const NpcOwnerCell key{grant.claim.previousOwner, grant.claim.cell};
    const auto batch = mImpl->npcs.find(key);
    if (batch == mImpl->npcs.end() || !isNpcSnapshotFresh(key)
        || batch->second.sequence < grant.seed.sequence || !sameHandoffRoster(grant.seed, batch->second)
        || !eligibleCombatHandoff(batch->second, grant.claim, mImpl->lastPlayerSnapshot)) return false;
    RakNet::BitStream out;
    if (!writeNpcCombatClaim(out, mImpl->peer->GetMyGUID(), grant.claim, grant.seed.sequence, true)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false))
        return false;
    mImpl->awaitingCombatConfirmation = grant;
    return true;
}

bool mwmp::ClientSession::isNpcHandoffPending(const PlayerCell& cell) const
{
    if (!isConnected()) return false;
    const auto seed = mImpl->provisionalNpcSeeds.find(cell);
    const NpcOwnerCell key{localPlayerId(), cell};
    const auto batch = mImpl->npcs.find(key);
    return seed != mImpl->provisionalNpcSeeds.end() && batch != mImpl->npcs.end()
        && batch->second.sequence == seed->second && isNpcSnapshotFresh(key);
}

void mwmp::ClientSession::finishNpcCombatGrant(const CombatGrant& grant)
{
    const auto it = mImpl->provisionalNpcSeeds.find(grant.claim.cell);
    if (!grant.confirmed || it == mImpl->provisionalNpcSeeds.end() || it->second != grant.seed.sequence) return;
    mImpl->provisionalNpcSeeds.erase(it);
    mImpl->npcSent.erase(grant.claim.cell);
}

bool mwmp::ClientSession::hasLocalNpcAuthority(const PlayerCell& cell) const
{
    return isConnected() && !isNpcHandoffPending(cell) && isNpcSnapshotFresh({mImpl->peer->GetMyGUID().g, cell});
}

bool mwmp::ClientSession::publishNpcs(const PlayerCell& cell, const std::vector<NpcState>& actors, bool complete)
{
    if (!isConnected() || !mImpl->sequence || !npcCellInScope(mImpl->publishedCell, cell)
        || mImpl->npcSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    if (!worldReplayReady() || isNpcHandoffPending(cell)
        || (mImpl->awaitingCombatConfirmation && mImpl->awaitingCombatConfirmation->claim.cell == cell)
        || (mImpl->pendingCombatClaim && mImpl->pendingCombatClaim->cell == cell
            && std::chrono::steady_clock::now() - mImpl->lastCombatClaim < npcAuthorityTimeout)) return false;
    NpcBatch value{mImpl->npcSequence + 1, cell, actors, complete};
    if (!validNpcBatch(value)) return false;
    const auto now = std::chrono::steady_clock::now();
    const auto last = mImpl->npcSent.find(cell);
    // Only skip unchanged updates while the server has echoed our current lease.
    const NpcOwnerCell key{mImpl->peer->GetMyGUID().g, cell};
    const auto echoed = mImpl->npcs.find(key);
    const auto acknowledgedSequence = echoed != mImpl->npcs.end() && isNpcSnapshotFresh(key)
        ? echoed->second.sequence : 0u;
    if (last != mImpl->npcSent.end()
        && npcSuppressUnchanged(last->second.value, value, acknowledgedSequence, last->second.sent, now))
    {
        ++mImpl->npcSuppressed;
        return true;
    }
    RakNet::BitStream out;
    if (!writeNpcBatch(out, mImpl->peer->GetMyGUID(), value)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->npcSequence = value.sequence;
    mImpl->npcSent.insert_or_assign(cell, Impl::SentNpc{std::move(value), now});
    return true;
}

const std::map<mwmp::NpcOwnerCell, mwmp::NpcBatch>& mwmp::ClientSession::npcSnapshots() const
{
    return mImpl->npcs;
}

mwmp::RemotePlayerId mwmp::ClientSession::localPlayerId() const
{
    return isConnected() ? mImpl->peer->GetMyGUID().g : 0;
}

bool mwmp::ClientSession::isLocalPlayer(RemotePlayerId id) const
{
    return isConnected() && mImpl->peer->GetMyGUID().g == id;
}

bool mwmp::ClientSession::isNpcSnapshotFresh(const NpcOwnerCell& key) const
{
    const auto it = mImpl->npcReceived.find(key);
    if (!isConnected() || !mImpl->npcs.contains(key) || it == mImpl->npcReceived.end()
        || !npcLeaseFresh(it->second, std::chrono::steady_clock::now())) return false;
    if (isLocalPlayer(key.first)) return npcCellInScope(mImpl->publishedCell, key.second);
    const auto owner = mImpl->remote.find(key.first);
    return owner != mImpl->remote.end() && isRemotePlayerFresh(key.first)
        && npcCellInScope(owner->second.cell, key.second);
}

unsigned mwmp::ClientSession::observedNpcTargets() const
{
    if (!isConnected()) return 0;
    unsigned count = 0;
    for (const auto& [owner, batch] : mImpl->npcs)
    {
        if (!isNpcSnapshotFresh(owner)) continue;
        for (const auto& npc : batch.actors)
        {
            if (!npc.targetPlayer || npc.targetPlayer != owner.first) continue;
            const bool local = isLocalPlayer(npc.targetPlayer);
            const auto remote = mImpl->remote.find(npc.targetPlayer);
            if (!local && (remote == mImpl->remote.end() || !isRemotePlayerFresh(npc.targetPlayer))) continue;
            const auto& cell = local ? mImpl->publishedCell : remote->second.cell;
            const auto stats = mImpl->statistics.find(npc.targetPlayer);
            const bool dead = local ? mImpl->sentStatistics.values.dead
                : stats != mImpl->statistics.end() && stats->second.values.dead;
            if (observedNpcTargetAllowed(owner.first, npc.targetPlayer, true,
                npcCellInScope(batch.cell, cell), dead)) ++count;
        }
    }
    return count;
}

bool mwmp::ClientSession::hasRemoteNpcAuthority(const PlayerCell& cell) const
{
    if (isNpcHandoffPending(cell)) return true;
    for (const auto& [owner, batch] : mImpl->npcs)
        if (!isLocalPlayer(owner.first) && batch.cell == cell && isNpcSnapshotFresh(owner)) return true;
    return false;
}

void mwmp::ClientSession::setNpcAppliedCount(unsigned count)
{
    mImpl->npcApplied = count;
}

unsigned mwmp::ClientSession::npcAppliedCount() const
{
    return mImpl->npcApplied;
}

unsigned mwmp::ClientSession::npcExpiredCount() const { return mImpl->npcExpired; }
unsigned mwmp::ClientSession::npcSuppressedCount() const { return mImpl->npcSuppressed; }

void mwmp::ClientSession::setNpcBindingSummary(const NpcBindingSummary& summary)
{
    mImpl->npcBinding = summary;
}

const mwmp::NpcBindingSummary& mwmp::ClientSession::npcBindingSummary() const
{
    return mImpl->npcBinding;
}

bool mwmp::ClientSession::sendChat(std::string_view text)
{
    if (!mImpl->connected || !mImpl->peer || !validChatText(text)
        || !mImpl->roster.contains(mImpl->peer->GetMyGUID().g)
        || mImpl->chatSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    const auto now = std::chrono::steady_clock::now();
    if (now - mImpl->lastChatSend < std::chrono::milliseconds(1000)) return false;
    PlayerChat message{mImpl->chatSequence + 1, std::string(text)};
    RakNet::BitStream out;
    if (!writeChat(out, mImpl->peer->GetMyGUID(), message)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->chatSequence = message.sequence;
    mImpl->lastChatSend = now;
    return true;
}

const std::map<mwmp::RemotePlayerId, mwmp::PlayerIdentity>& mwmp::ClientSession::roster() const
{
    return mImpl->roster;
}

std::vector<mwmp::ClientSession::InteractionEvent> mwmp::ClientSession::takeInteractionEvents()
{
    std::vector<InteractionEvent> result;
    result.swap(mImpl->events);
    return result;
}

bool mwmp::ClientSession::setMuted(std::uint16_t slot, bool muted)
{
    if (!mImpl->peer) return false;
    for (const auto& [guid, player] : mImpl->roster)
    {
        if (player.slot != slot || guid == mImpl->peer->GetMyGUID().g) continue;
        if (muted) mImpl->muted.insert(guid);
        else mImpl->muted.erase(guid);
        return true;
    }
    return false;
}

bool mwmp::ClientSession::publishStatistics(const StatisticsValues& values)
{
    if (!mImpl->connected || !mImpl->peer || !mImpl->sequence) return false;
    const auto now = std::chrono::steady_clock::now();
    if (mImpl->sentStatistics.revision && values == mImpl->sentStatistics.values
        && mImpl->acceptedStatistics.revision == mImpl->sentStatistics.revision
        && now - mImpl->lastStatisticsSend < std::chrono::seconds(5)) return true;
    // Periodic full refresh recovers state that reached a peer before its first player snapshot.
    if (now - mImpl->lastStatisticsSend < std::chrono::milliseconds(250)) return true;
    if (mImpl->sentStatistics.revision == std::numeric_limits<std::uint32_t>::max()) return false;
    PlayerStatistics state{mImpl->sentStatistics.revision + 1, values};
    RakNet::BitStream out;
    if (!writeStatistics(out, mImpl->peer->GetMyGUID(), state)) return false;
    if (!mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->sentStatistics = std::move(state);
    mImpl->lastStatisticsSend = now;
    return true;
}

const mwmp::PlayerStatistics& mwmp::ClientSession::acknowledgedStatistics() const
{
    return mImpl->acceptedStatistics;
}

const std::map<mwmp::RemotePlayerId, mwmp::PlayerStatistics>& mwmp::ClientSession::remoteStatistics() const
{
    return mImpl->statistics;
}

bool mwmp::ClientSession::publishDialogue(const DialogueValues& values, bool newOpening)
{
    if (!isConnected() || !mImpl->sequence || (values.active && !npcCellInScope(mImpl->publishedCell, values.cell))) return false;
    if (!worldReplayReady()) return true;
    const auto now = std::chrono::steady_clock::now();
    if (!newOpening && mImpl->sentDialogue.revision)
    {
        // Keep a reliable request in flight for a heartbeat. Otherwise a 200 ms
        // RTT can cause every echo to arrive after its revision was replaced.
        if (mImpl->sentDialogue.revision != mImpl->acceptedDialogue.revision
            && now - mImpl->lastDialogueSend < dialogueHeartbeat
            && values.active == mImpl->sentDialogue.values.active) return true;
        if (mImpl->acceptedDialogue.revision == mImpl->sentDialogue.revision
            && mImpl->acceptedDialogue.values == values
            && (!values.active || now - mImpl->lastDialogueSend < dialogueHeartbeat)) return true;
    }
    if (now - mImpl->lastDialogueSend < std::chrono::milliseconds(200)) return true;
    if (mImpl->sentDialogue.revision == std::numeric_limits<std::uint32_t>::max()) return false;
    DialogueSession value{mImpl->sentDialogue.revision + 1, values};
    RakNet::BitStream out;
    if (!writeDialogueSession(out, mImpl->peer->GetMyGUID(), value)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->dialogueRequests.remember(value, now);
    mImpl->sentDialogue = std::move(value); mImpl->lastDialogueSend = now;
    return true;
}
std::uint32_t mwmp::ClientSession::lastDialogueRevision() const { return mImpl->sentDialogue.revision; }
bool mwmp::ClientSession::hasDialogueGrant(const DialogueValues& actor) const
{
    return isConnected() && worldReplayReady() && sameDialogueActor(actor, mImpl->acceptedDialogue.values)
        && sameDialogueActor(actor, mImpl->sentDialogue.values) && npcCellInScope(mImpl->publishedCell, actor.cell)
        && dialogueFresh(mImpl->dialogueGrantedAt, std::chrono::steady_clock::now());
}
const mwmp::DialogueSession& mwmp::ClientSession::acknowledgedDialogue() const { return mImpl->acceptedDialogue; }
const std::map<mwmp::RemotePlayerId, mwmp::DialogueSession>& mwmp::ClientSession::remoteDialogues() const { return mImpl->dialogues; }
bool mwmp::ClientSession::isDialogueFresh(RemotePlayerId owner) const
{
    const auto value = mImpl->dialogues.find(owner);
    const auto stamp = mImpl->dialogueReceived.find(owner);
    const auto player = mImpl->remote.find(owner);
    return isConnected() && value != mImpl->dialogues.end() && value->second.values.active
        && stamp != mImpl->dialogueReceived.end() && dialogueFresh(stamp->second, std::chrono::steady_clock::now())
        && player != mImpl->remote.end() && isRemotePlayerFresh(owner)
        && npcCellInScope(player->second.cell, value->second.values.cell);
}

bool mwmp::ClientSession::publishRegionWeather(const PlayerCell& cell, const std::string& region, std::int32_t target)
{
    if (!isConnected() || !mImpl->sequence || cell != mImpl->publishedCell) return false;
    if (!worldReplayReady()) return true;
    const auto known = mImpl->weather.find(region);
    if (known != mImpl->weather.end() && known->second.owner && !isLocalPlayer(known->second.owner)) return true;
    if (known != mImpl->weather.end() && !known->second.owner && target != known->second.target) return true;
    const auto now = std::chrono::steady_clock::now();
    if (now - mImpl->lastWeatherSend < std::chrono::milliseconds(500)) return true;
    const auto& previous = mImpl->sentWeather;
    if (previous.sequence && previous.cell == cell && previous.region == region && previous.target == target
        && now - mImpl->lastWeatherSend < regionWeatherHeartbeat) return true;
    if (previous.sequence == std::numeric_limits<std::uint32_t>::max()) return false;
    RegionWeatherProposal value{previous.sequence + 1, cell, region, target};
    RakNet::BitStream out;
    if (!writeRegionWeather(out, mImpl->peer->GetMyGUID(), value)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->sentWeather = std::move(value); mImpl->lastWeatherSend = now;
    return true;
}
const mwmp::RegionalWeather& mwmp::ClientSession::regionalWeather() const { return mImpl->weather; }

bool mwmp::ClientSession::publishGlobals(const SharedGlobals& values)
{
    if (!isConnected() || !mImpl->sequence || mImpl->publishedCell.kind == CellKind::Unavailable
        || !validSharedGlobals(values)) return false;
    if (!worldReplayReady()) return true;
    const auto& checkpoint = mImpl->globals;
    if (!mImpl->world.owner || !isLocalPlayer(mImpl->world.owner)) return true;
    if (checkpoint.owner && !isLocalPlayer(checkpoint.owner)) return true;
    if (checkpoint.revision && (!sameGlobalSchema(checkpoint.values, values)
        || (!checkpoint.owner && checkpoint.values != values))) return false;
    const auto now = std::chrono::steady_clock::now();
    if (now - mImpl->lastGlobalsSend < std::chrono::milliseconds(500)) return true;
    const auto& sent = mImpl->sentGlobals;
    if (sent.sequence && sent.baseRevision == checkpoint.revision && sent.values == values
        && now - mImpl->lastGlobalsSend < worldHeartbeat) return true;
    // The global checkpoint has no independent timeout; the world lease governs authority.
    if (checkpoint.owner && checkpoint.values == values) return true;
    if (sent.sequence == std::numeric_limits<std::uint32_t>::max()) return false;
    GlobalProposal proposal{sent.sequence + 1, checkpoint.revision, values};
    RakNet::BitStream out;
    if (!writeGlobals(out, mImpl->peer->GetMyGUID(), proposal)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->sentGlobals = std::move(proposal); mImpl->lastGlobalsSend = now;
    return true;
}
const mwmp::GlobalCheckpoint& mwmp::ClientSession::sharedGlobals() const { return mImpl->globals; }
const mwmp::CellProgressMap& mwmp::ClientSession::cellProgress() const { return mImpl->progress; }
bool mwmp::ClientSession::worldReplayReady() const { return isConnected() && mImpl->replayReady; }
bool mwmp::ClientSession::worldWasRecovered() const { return worldReplayReady() && mImpl->recoveredWorld; }

bool mwmp::ClientSession::publishWorld(const WorldValues& values)
{
    if (!isConnected() || !mImpl->sequence || mImpl->publishedCell.kind == CellKind::Unavailable || !validWorldValues(values)) return false;
    if (!worldReplayReady()) return true;
    if (mImpl->world.owner && !isLocalPlayer(mImpl->world.owner)) return true;
    if (mImpl->world.revision && !mImpl->world.owner
        && !recoveredClockCompatible(mImpl->world, values)) return true;
    if (mImpl->world.revision && worldHours(values) < worldHours(mImpl->world.values)) return true;
    const auto now = std::chrono::steady_clock::now();
    if (now - mImpl->lastWorldSend < std::chrono::milliseconds(500)) return true;
    if (mImpl->sentWorld.sequence && mImpl->sentWorld.values == values && now - mImpl->lastWorldSend < worldHeartbeat) return true;
    if (mImpl->sentWorld.sequence == std::numeric_limits<std::uint32_t>::max()) return false;
    WorldProposal value{mImpl->sentWorld.sequence + 1, values};
    RakNet::BitStream out;
    if (!writeWorldProposal(out, mImpl->peer->GetMyGUID(), value)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->sentWorld = value; mImpl->lastWorldSend = now;
    return true;
}
const mwmp::SharedWorld& mwmp::ClientSession::sharedWorld() const { return mImpl->world; }

bool mwmp::ClientSession::publishJournal(const JournalValues& values)
{
    if (!isConnected() || !mImpl->sequence || mImpl->publishedCell.kind == CellKind::Unavailable) return false;
    const auto now = std::chrono::steady_clock::now();
    if (!worldReplayReady()) return true;
    const bool unchanged = mImpl->sentJournal.revision && mImpl->sentJournal.values == values;
    const bool acknowledged = mImpl->acceptedJournal.revision == mImpl->sentJournal.revision;
    if (unchanged && acknowledged && now - mImpl->lastJournalSend < journalHeartbeat) return true;
    if (now - mImpl->lastJournalSend < std::chrono::milliseconds(500)) return true;
    if (!unchanged && mImpl->sentJournal.revision == std::numeric_limits<std::uint32_t>::max()) return false;
    PlayerJournal value{unchanged ? mImpl->sentJournal.revision : mImpl->sentJournal.revision + 1, values};
    RakNet::BitStream out;
    if (!writeJournal(out, mImpl->peer->GetMyGUID(), value)
        || !mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false)) return false;
    mImpl->sentJournal = std::move(value); mImpl->lastJournalSend = now;
    return true;
}
const mwmp::PlayerJournal& mwmp::ClientSession::acknowledgedJournal() const { return mImpl->acceptedJournal; }
const std::map<mwmp::RemotePlayerId, mwmp::PlayerJournal>& mwmp::ClientSession::remoteJournals() const { return mImpl->journals; }

const mwmp::QuestAuthoritySnapshot& mwmp::ClientSession::questAuthority() const { return mImpl->questAuthority; }
bool mwmp::ClientSession::authorizesQuestStage(RemotePlayerId owner, const PlayerJournal& journal, const JournalRecord& next, bool finished) const
{
    if (!worldReplayReady() || mImpl->publishedCell.kind == CellKind::Unavailable) return false;
    const auto remote = mImpl->remote.find(owner);
    const auto stamp = mImpl->journalReceived.find(owner);
    const auto current = mImpl->journals.find(owner);
    if (remote == mImpl->remote.end() || !isRemotePlayerFresh(owner) || remote->second.cell.kind == CellKind::Unavailable
        || stamp == mImpl->journalReceived.end() || !journalFresh(stamp->second, std::chrono::steady_clock::now())
        || current == mImpl->journals.end() || current->second.revision != journal.revision || current->second.values != journal.values) return false;
    const auto found = mImpl->questAuthority.entries.find(next.quest);
    return found != mImpl->questAuthority.entries.end() && authorityMatches(found->second, owner, journal, next, finished);
}

const mwmp::ObjectState* mwmp::ClientSession::sharedContainer(const PlayerCell& cell,
    ObjectKey key, std::string_view base) const
{
    if (!worldReplayReady() || cell != mImpl->publishedCell) return nullptr;
    const auto progress = mImpl->progress.find(cell);
    if (progress == mImpl->progress.end() || !progress->second.archive) return nullptr;
    const auto* saved = findContainer(*progress->second.archive, key, base);
    if (!saved) return nullptr;
    for (const auto& [owner, batch] : mImpl->objects)
    {
        if (owner.second != cell || !isObjectSnapshotFresh(owner)) continue;
        const auto* live = findContainer(batch, key, base);
        if (live && live->container == saved->container && live->door == saved->door) return live;
    }
    return nullptr;
}

const mwmp::ObjectState* mwmp::ClientSession::sharedGroundStack(const PlayerCell& cell,
    ObjectKey key, std::string_view base) const
{
    if (!worldReplayReady() || cell != mImpl->publishedCell) return nullptr;
    const auto progress = mImpl->progress.find(cell);
    if (progress == mImpl->progress.end() || !progress->second.archive) return nullptr;
    const auto* saved = findGroundStack(*progress->second.archive, key, base);
    if (!saved || !saved->count) return nullptr;
    if (key.first == sharedDropFile) return saved;
    for (const auto& [owner, batch] : mImpl->objects)
    {
        if (owner.second != cell || !isObjectSnapshotFresh(owner)) continue;
        const auto* live = findGroundStack(batch, key, base);
        if (live && live->count == saved->count) return live;
    }
    return nullptr;
}

bool mwmp::ClientSession::requestContainerTransfer(const PlayerCell& cell, const ObjectState& box,
    ContainerOp op, const std::string& item, std::uint32_t count, const InventoryItems& current,
    const std::function<bool()>& reserveDeposit)
{
    if (!isConnected() || !mImpl->peer || mImpl->transfer
        || mImpl->transferSequence == std::numeric_limits<std::uint32_t>::max()) return false;
    if (!worldReplayReady() || cell != mImpl->publishedCell) return false;
    const auto saved = mImpl->progress.find(cell);
    if (saved == mImpl->progress.end() || !saved->second.archive) return false;
    const auto* live = op == ContainerOp::GroundDrop ? &box : op == ContainerOp::GroundTake
        ? sharedGroundStack(cell, objectKey(box), box.baseId) : sharedContainer(cell, objectKey(box), box.baseId);
    if (!live || (op == ContainerOp::GroundTake ? live->count != box.count : live->container != box.container)) return false;
    const auto& inv = mImpl->acceptedInventory;
    if (!inv.revision || inv.items != current || mImpl->sentInventory.revision != inv.revision)
    {
        publishInventory(current);
        return false;
    }
    const auto& progress = mImpl->progress.at(cell);
    ContainerTransfer request{localPlayerId(), mImpl->transferSequence + 1, cell, objectKey(box),
        box.baseId, progress.revision, inv.revision, op, item, count};
    if (op == ContainerOp::GroundDrop) request.dropPosition = box.position;
    auto plan = planTransfer(request, progress, ObjectBatch{1, cell, {*live}, false}, inv);
    if (!plan) return false;
    RakNet::BitStream out;
    if (!writeTransfer(out, mImpl->peer->GetMyGUID(), TransferStatus::Request, request)) return false;
    if (mTransferCheckpointHook && !mTransferCheckpointHook(request)) return false;
    PendingTransfer pending{std::move(request), std::move(*plan), current};
    if ((op == ContainerOp::Put || op == ContainerOp::GroundDrop) && (!reserveDeposit || !reserveDeposit())) return false;
    if (!mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false))
        return false;
    ++mImpl->transferSequence;
    mImpl->transfer.emplace(std::move(pending));
    mImpl->lastTransferQuery = std::chrono::steady_clock::now();
    return true;
}

const mwmp::ClientSession::PendingTransfer* mwmp::ClientSession::pendingTransfer() const
{
    return mImpl->transfer ? &*mImpl->transfer : nullptr;
}

void mwmp::ClientSession::markTransferSettlementFailed()
{
    if (mImpl->transfer && transferSettled(mImpl->transfer->status))
        mImpl->transfer->settlementFailed = true;
}

void mwmp::ClientSession::finishTransfer()
{
    if (!mImpl->transfer || !transferSettled(mImpl->transfer->status)) return;
    if (mImpl->transfer->status == TransferStatus::Accepted && mImpl->transfer->request.origin == localPlayerId())
        mImpl->sentInventory = mImpl->acceptedInventory = mImpl->transfer->plan.inventory;
    mImpl->transfer.reset();
}

bool mwmp::ClientSession::publishInventory(const InventoryItems& items)
{
    if (mImpl->transfer) return false;
    if (!mImpl->connected || !mImpl->peer || !mImpl->sequence) return false;
    const auto now = std::chrono::steady_clock::now();
    if (mImpl->sentInventory.revision && items == mImpl->sentInventory.items
        && mImpl->acceptedInventory.revision == mImpl->sentInventory.revision) return true;
    if (now - mImpl->lastInventorySend < std::chrono::milliseconds(500)) return true;
    if (mImpl->sentInventory.revision == std::numeric_limits<std::uint32_t>::max()) return false;
    PlayerInventory value{mImpl->sentInventory.revision + 1, items};
    RakNet::BitStream out;
    if (!writeInventory(out, mImpl->peer->GetMyGUID(), value)) return false;
    if (!mImpl->peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false))
        return false;
    mImpl->sentInventory = std::move(value);
    mImpl->lastInventorySend = now;
    return true;
}

const mwmp::PlayerInventory& mwmp::ClientSession::acknowledgedInventory() const
{
    return mImpl->acceptedInventory;
}

const std::map<mwmp::RemotePlayerId, mwmp::PlayerInventory>& mwmp::ClientSession::remoteInventories() const
{
    return mImpl->inventories;
}

const std::map<mwmp::RemotePlayerId, mwmp::PlayerSnapshot>& mwmp::ClientSession::remoteSnapshots() const
{
    return mImpl->remote;
}

bool mwmp::ClientSession::isRemotePlayerFresh(RemotePlayerId id) const
{
    const auto found = mImpl->remoteReceived.find(id);
    return isConnected() && found != mImpl->remoteReceived.end()
        && mImpl->remote.contains(id)
        && std::chrono::steady_clock::now() - found->second < std::chrono::seconds(3);
}

bool mwmp::ClientSession::poll()
{
    if (!mImpl->connected || !mImpl->peer) return false;
    // Only the new bounded snapshot messages are applied; legacy gameplay is not restored.
    // Bound work per frame to prevent a packet backlog from stalling rendering.
    for (unsigned i = 0; i < 128; ++i)
    {
        auto* raw = mImpl->peer->Receive();
        if (!raw) break;
        std::unique_ptr<RakNet::Packet, PacketDeleter> packet(raw, {mImpl->peer.get()});
        if (!packet->data || !packet->length || packet->systemAddress != mImpl->server) continue;
        if (failure(packet->data[0]))
        {
            // Release the received packet before destroying the peer that owns it.
            packet.reset();
            mImpl->connected = false;
            disconnect();
            return false;
        }
        const auto id = packet->data[0];
        const unsigned cap = id == ID_MT_CONTAINER_TRANSFER ? maxTransferPacketBytes
            : id == ID_MT_NPC_COMBAT ? maxNpcCombatClaimBytes : id == ID_MT_DOOR_REQUEST ? 1024u : id == ID_MT_OBJECT_SNAPSHOT ? maxObjectPacketBytes
            : id == ID_MT_NPC_SNAPSHOT ? maxNpcPacketBytes
            : id == ID_MT_DIALOGUE_SESSION ? maxDialoguePacketBytes
            : id == ID_MT_WORLD_REPLAY ? maxWorldReplayPacketBytes
            : id == ID_MT_CELL_PROGRESS ? maxCellProgressPacketBytes
            : id == ID_MT_GLOBAL_STATE ? maxGlobalPacketBytes
            : id == ID_MT_REGION_WEATHER_STATE ? maxRegionWeatherPacketBytes
            : id == ID_MT_WORLD_STATE ? maxWorldPacketBytes
            : id == ID_MT_QUEST_AUTHORITY ? maxQuestAuthorityPacketBytes
            : id == ID_MT_PLAYER_JOURNAL ? maxJournalPacketBytes
            : id == ID_MT_PLAYER_INVENTORY ? maxInventoryPacketBytes
            : id == ID_MT_PLAYER_STATISTICS ? maxStatisticsPacketBytes
            : (id == ID_MT_PLAYER_PRESENCE || id == ID_MT_PLAYER_CHAT) ? maxInteractionPacketBytes : maxSnapshotBytes;
        if (packet->length > cap) continue;
        if (id != ID_MT_PLAYER_SNAPSHOT && id != ID_MT_PLAYER_LEAVE && id != ID_MT_PLAYER_INVENTORY
            && id != ID_MT_PLAYER_STATISTICS && id != ID_MT_PLAYER_PRESENCE && id != ID_MT_PLAYER_CHAT
            && id != ID_MT_CONTAINER_TRANSFER
            && id != ID_MT_NPC_COMBAT && id != ID_MT_DOOR_REQUEST && id != ID_MT_NPC_SNAPSHOT && id != ID_MT_OBJECT_SNAPSHOT && id != ID_MT_OBJECT_RELEASE && id != ID_MT_PLAYER_JOURNAL && id != ID_MT_DIALOGUE_SESSION && id != ID_MT_QUEST_AUTHORITY && id != ID_MT_WORLD_STATE && id != ID_MT_REGION_WEATHER_STATE && id != ID_MT_GLOBAL_STATE && id != ID_MT_CELL_PROGRESS && id != ID_MT_WORLD_REPLAY) continue;
        RakNet::BitStream input(packet->data, packet->length, false);
        unsigned char type{};
        RakNet::RakNetGUID guid;
        if (!input.Read(type) || !input.Read(guid)) continue;
        if (type == ID_MT_CONTAINER_TRANSFER)
        {
            ContainerTransfer request;
            TransferStatus result{};
            if (guid == packet->guid && mImpl->transfer && !transferSettled(mImpl->transfer->status)
                && readTransfer(input, result, request)
                && (transferSettled(result) || result == TransferStatus::Unknown)
                && mImpl->transfer->request == request)
            {
                if (result == TransferStatus::Unknown && mImpl->transfer->status != TransferStatus::Unknown)
                    std::cerr << "MT_CONTAINER_TRANSFER_REVIEW unknown receipt origin=" << request.origin
                              << " sequence=" << request.sequence << std::endl;
                mImpl->transfer->status = result;
            }
            continue;
        }
        if (type == ID_MT_WORLD_REPLAY)
        {
            WorldReplay value;
            if (!mImpl->replayReady && guid == packet->guid && readWorldReplay(input, value)
                && worldReplayMatches(value, mImpl->world.revision, mImpl->globals.revision,
                    mImpl->weather.size(), mImpl->progress.size(), mImpl->questAuthority.revision))
            {
                RakNet::BitStream ack;
                if (writeWorldReplay(ack, mImpl->peer->GetMyGUID(), value, true)
                    && mImpl->peer->Send(&ack, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false))
                {
                    mImpl->recoveredWorld = value.recovered;
                    mImpl->replayReady = true;
                }
            }
            continue;
        }
        if (type == ID_MT_CELL_PROGRESS)
        {
            CellProgress value;
            if (guid == packet->guid && readCellProgress(input, guid, value))
            {
                const auto old = mImpl->progress.find(value.cell);
                if ((old == mImpl->progress.end() && mImpl->progress.size() < maxProgressCells)
                    || (old != mImpl->progress.end() && value.revision > old->second.revision))
                {
                    const auto cell = value.cell;
                    for (auto& [owner, batch] : mImpl->objects)
                        if (batch.cell == cell)
                        {
                            reconcileContainerPayloads(batch, value);
                            reconcileGroundCounts(batch, value);
                        }
                    mImpl->progress.insert_or_assign(cell, std::move(value));
                }
            }
            continue;
        }
        if (type == ID_MT_GLOBAL_STATE)
        {
            GlobalCheckpoint value;
            if (guid == packet->guid && readGlobals(input, value) && value.revision > mImpl->globals.revision)
                mImpl->globals = std::move(value);
            continue;
        }
        if (type == ID_MT_REGION_WEATHER_STATE)
        {
            RegionWeatherState value;
            if (guid == packet->guid && readRegionWeather(input, value))
            {
                const auto old = mImpl->weather.find(value.region);
                if ((old == mImpl->weather.end() && mImpl->weather.size() < maxWeatherRegions)
                    || (old != mImpl->weather.end() && value.revision > old->second.revision))
                {
                    const auto id = value.region;
                    mImpl->weather.insert_or_assign(id, std::move(value));
                }
            }
            continue;
        }
        if (type == ID_MT_WORLD_STATE)
        {
            SharedWorld value;
            if (guid == packet->guid && readSharedWorld(input, value) && value.revision > mImpl->world.revision)
                mImpl->world = value;
            continue;
        }
        if (type == ID_MT_QUEST_AUTHORITY)
        {
            QuestAuthoritySnapshot value;
            if (guid == packet->guid && readQuestAuthority(input, value) && value.revision > mImpl->questAuthority.revision)
                mImpl->questAuthority = std::move(value);
            continue;
        }
        if (type == ID_MT_DOOR_REQUEST)
        {
            ObjectBatch request;
            const auto remote = mImpl->remote.find(guid.g);
            if (readObjectBatch(input, request) && validObjectRequest(request)
                && !isLocalPlayer(guid.g) && remote != mImpl->remote.end()
                && isRemotePlayerFresh(guid.g) && remote->second.cell == request.cell
                && hasLocalObjectAuthority(request.cell))
            {
                auto& watermark = mImpl->doorRequestWatermarks[guid.g];
                if (request.sequence <= watermark) continue;
                watermark = request.sequence;
                if (mImpl->doorRequests.size() < 32)
                    mImpl->doorRequests.push_back({guid.g, std::move(request), std::chrono::steady_clock::now()});
            }
            continue;
        }
        if (type == ID_MT_OBJECT_RELEASE)
        {
            PlayerCell cell; std::uint32_t sequence{};
            if (!readObjectRelease(input, cell, sequence)) continue;
            const NpcOwnerCell key{guid.g, cell};
            auto old = mImpl->objects.find(key);
            if (old == mImpl->objects.end() || objectReleaseApplies(old->second.sequence, sequence))
            {
                if (old != mImpl->objects.end()) mImpl->objects.erase(old);
                mImpl->objectReceived.erase(key);
                if (isLocalPlayer(guid.g)) mImpl->objectGrantedAt.erase(cell);
                ++mImpl->objectReleases;
            }
            auto& watermark = mImpl->objectWatermarks[guid.g];
            watermark = std::max(watermark, sequence);
            continue;
        }
        if (type == ID_MT_OBJECT_SNAPSHOT)
        {
            ObjectBatch value;
            if (!readObjectBatch(input, value) || value.interaction != WorldInteraction::None) continue;
            if (const auto saved = mImpl->progress.find(value.cell); saved != mImpl->progress.end())
                reconcileGroundCounts(value, saved->second);
            const auto remote = mImpl->remote.find(guid.g);
            if (guid == mImpl->peer->GetMyGUID() ? !npcCellInScope(mImpl->publishedCell, value.cell)
                : remote == mImpl->remote.end() || !npcCellInScope(remote->second.cell, value.cell)) continue;
            const auto watermark = mImpl->objectWatermarks.find(guid.g);
            if (watermark != mImpl->objectWatermarks.end() && watermark->second >= value.sequence) continue;
            mImpl->objectWatermarks.insert_or_assign(guid.g, value.sequence);
            const NpcOwnerCell key{guid.g, value.cell};
            if (isLocalPlayer(guid.g))
            {
                const auto sent = mImpl->objectSentAt.find(value.sequence);
                if (sent != mImpl->objectSentAt.end() && sent->second.first == value.cell
                    && objectLocalGrantFresh(sent->second.second, std::chrono::steady_clock::now()))
                    mImpl->objectGrantedAt.insert_or_assign(value.cell, sent->second.second);
                else mImpl->objectGrantedAt.erase(value.cell);
                if (sent != mImpl->objectSentAt.end()) mImpl->objectSentAt.erase(sent);
                // Keep accepted ownership bookkeeping without renewing an expired action grant.
            }
            else mImpl->objectGrantedAt.erase(value.cell);
            std::erase_if(mImpl->objects, [&](const auto& entry) {
                if (entry.first.first == guid.g || entry.first.second != value.cell) return false;
                mImpl->objectReceived.erase(entry.first); return true;
            });
            mImpl->objects.insert_or_assign(key, std::move(value));
            mImpl->objectReceived.insert_or_assign(key, std::chrono::steady_clock::now());
            continue;
        }
        CombatMessage combatMode{};
        if (type == ID_MT_NPC_COMBAT && (!readCombatMessage(input, combatMode) || combatMode == CombatMessage::Request)) continue;
        if (type == ID_MT_NPC_COMBAT && combatMode == CombatMessage::Ack)
        {
            NpcCombatClaim claim; std::uint32_t seed{};
            if (guid != packet->guid || !readNpcCombatClaim(input, claim, seed) || !seed
                || !mImpl->awaitingCombatConfirmation) continue;
            const auto& pending = *mImpl->awaitingCombatConfirmation;
            if (pending.claim != claim) continue;
            const NpcOwnerCell key{localPlayerId(), claim.cell};
            const auto batch = mImpl->npcs.find(key);
            if (claim.cell == mImpl->publishedCell && !mImpl->sentStatistics.values.dead
                && isNpcHandoffPending(claim.cell) && batch != mImpl->npcs.end()
                && batch->second.sequence == seed && isNpcSnapshotFresh(key)
                && std::chrono::steady_clock::now() - mImpl->lastCombatClaim < npcAuthorityTimeout
                && sameHandoffRoster(pending.seed, batch->second)
                && eligibleCombatHandoff(batch->second, claim, mImpl->lastPlayerSnapshot))
            {
                mImpl->combatGrant = pending;
                mImpl->combatGrant->seed = batch->second;
                mImpl->combatGrant->confirmed = true;
            }
            mImpl->awaitingCombatConfirmation.reset();
            continue;
        }
        if (type == ID_MT_NPC_COMBAT && combatMode == CombatMessage::Grant)
        {
            NpcCombatClaim claim; std::uint32_t seed{};
            if (guid != packet->guid || !readNpcCombatClaim(input, claim, seed) || !seed
                || !mImpl->pendingCombatClaim || claim != *mImpl->pendingCombatClaim
                || claim.cell != mImpl->publishedCell
                || std::chrono::steady_clock::now() - mImpl->lastCombatClaim >= std::chrono::seconds(2))
                continue;
            // The grant references the old owner's ordered snapshot. Do not
            // pause its simulation or create a local lease before confirmation.
            const NpcOwnerCell key{claim.previousOwner, claim.cell};
            const auto batch = mImpl->npcs.find(key);
            if (batch != mImpl->npcs.end() && batch->second.sequence == seed
                && isNpcSnapshotFresh(key) && eligibleCombatHandoff(batch->second, claim, mImpl->lastPlayerSnapshot))
                mImpl->combatGrant = CombatGrant{claim, batch->second, mImpl->pendingCombatHit};
            mImpl->pendingCombatClaim.reset();
            mImpl->pendingCombatHit = {};
            continue;
        }
        if (type == ID_MT_NPC_SNAPSHOT)
        {
            NpcBatch value;
            if (!readNpcBatch(input, value)) continue;
            const auto remote = mImpl->remote.find(guid.g);
            if (guid == mImpl->peer->GetMyGUID() ? !npcCellInScope(mImpl->publishedCell, value.cell)
                : remote == mImpl->remote.end() || !npcCellInScope(remote->second.cell, value.cell)) continue;
            const NpcOwnerCell key{guid.g, value.cell};
            const auto old = mImpl->npcs.find(key);
            if (old == mImpl->npcs.end() || old->second.sequence < value.sequence)
            {
                // The server accepted a new owner; discard any previous owner for this cell.
                for (auto it = mImpl->npcs.begin(); it != mImpl->npcs.end();)
                {
                    if (it->first.first != guid.g && it->second.cell == value.cell)
                    {
                        mImpl->npcReceived.erase(it->first);
                        it = mImpl->npcs.erase(it);
                    }
                    else ++it;
                }
                if (isLocalPlayer(guid.g) && provisionalNpcSeed(value.sequence, mImpl->npcSequence,
                    (mImpl->pendingCombatClaim && mImpl->pendingCombatClaim->cell == value.cell)
                        || (mImpl->awaitingCombatConfirmation
                            && mImpl->awaitingCombatConfirmation->claim.cell == value.cell)))
                {
                    // The server seed may be older than a send in another cell.
                    mImpl->npcSequence = std::max(mImpl->npcSequence, value.sequence);
                    mImpl->provisionalNpcSeeds.insert_or_assign(value.cell, value.sequence);
                    mImpl->npcSent.erase(value.cell);
                }
                mImpl->npcs.insert_or_assign(key, std::move(value));
                mImpl->npcReceived.insert_or_assign(key, std::chrono::steady_clock::now());
            }
            continue;
        }
        if (type == ID_MT_PLAYER_PRESENCE)
        {
            PlayerIdentity identity;
            if (!readPresence(input, identity)) continue;
            const auto [it, inserted] = mImpl->roster.emplace(guid.g, identity);
            if (inserted)
                mImpl->pushEvent({InteractionEvent::Kind::Joined, guid.g, std::move(identity), {}});
            continue;
        }
        if (type == ID_MT_PLAYER_CHAT)
        {
            PlayerChat message;
            const auto person = mImpl->roster.find(guid.g);
            if (person == mImpl->roster.end() || !readChat(input, message)) continue;
            auto& previous = mImpl->chatSequences[guid.g];
            if (message.sequence <= previous) continue;
            previous = message.sequence;
            if (!mImpl->muted.contains(guid.g))
                mImpl->pushEvent({InteractionEvent::Kind::Chat, guid.g, person->second, std::move(message.text)});
            continue;
        }
        if (type == ID_MT_PLAYER_STATISTICS)
        {
            PlayerStatistics value;
            if (!readStatistics(input, value)) continue;
            if (guid == mImpl->peer->GetMyGUID())
            {
                if (value.revision > mImpl->acceptedStatistics.revision && value.revision == mImpl->sentStatistics.revision
                    && value.values == mImpl->sentStatistics.values)
                    mImpl->acceptedStatistics = std::move(value);
            }
            else if (mImpl->remote.contains(guid.g))
            {
                const auto old = mImpl->statistics.find(guid.g);
                if (old == mImpl->statistics.end() || old->second.revision < value.revision)
                    mImpl->statistics.insert_or_assign(guid.g, std::move(value));
            }
            continue;
        }
        if (type == ID_MT_DIALOGUE_SESSION)
        {
            DialogueSession value;
            if (!readDialogueSession(input, value)) continue;
            if (isLocalPlayer(guid.g))
            {
                if (const auto sent = mImpl->dialogueRequests.acknowledge(value,
                        mImpl->acceptedDialogue.revision, std::chrono::steady_clock::now()))
                {
                    // A delayed echo renews only its own original submission,
                    // not the most recently queued heartbeat.
                    mImpl->dialogueGrantedAt = *sent;
                    mImpl->acceptedDialogue = std::move(value);
                }
            }
            else if (mImpl->remote.contains(guid.g))
            {
                const auto old = mImpl->dialogues.find(guid.g);
                if (value.values.active && !npcCellInScope(mImpl->remote.at(guid.g).cell, value.values.cell))
                    continue;
                if (old == mImpl->dialogues.end() || old->second.revision < value.revision)
                {
                    mImpl->dialogues.insert_or_assign(guid.g, std::move(value));
                    mImpl->dialogueReceived.insert_or_assign(guid.g, std::chrono::steady_clock::now());
                }
            }
            continue;
        }
        if (type == ID_MT_PLAYER_JOURNAL)
        {
            PlayerJournal value;
            if (!readJournal(input, value)) continue;
            if (isLocalPlayer(guid.g))
            {
                if (value.revision == mImpl->sentJournal.revision && value.values == mImpl->sentJournal.values
                    && value.revision > mImpl->acceptedJournal.revision)
                    mImpl->acceptedJournal = std::move(value);
            }
            else if (mImpl->remote.contains(guid.g))
            {
                const auto old = mImpl->journals.find(guid.g);
                if (mImpl->remote.at(guid.g).cell.kind != CellKind::Unavailable
                    && (old == mImpl->journals.end() || journalRevisionAcceptable(old->second, value)))
                {
                    mImpl->journals.insert_or_assign(guid.g, std::move(value));
                    mImpl->journalReceived.insert_or_assign(guid.g, std::chrono::steady_clock::now());
                }
            }
            continue;
        }
        if (type == ID_MT_PLAYER_INVENTORY)
        {
            PlayerInventory value;
            if (!readInventory(input, value)) continue;
            if (guid == mImpl->peer->GetMyGUID())
            {
                if (value.revision > mImpl->acceptedInventory.revision && value.revision <= mImpl->sentInventory.revision)
                    mImpl->acceptedInventory = std::move(value);
            }
            else if (mImpl->remote.contains(guid.g))
            {
                const auto old = mImpl->inventories.find(guid.g);
                if (old == mImpl->inventories.end() || old->second.revision < value.revision)
                    mImpl->inventories.insert_or_assign(guid.g, std::move(value));
            }
            continue;
        }
        if (guid == mImpl->peer->GetMyGUID()) continue;
        if (type == ID_MT_PLAYER_LEAVE)
        {
            if (input.GetNumberOfUnreadBits() == 0)
            {
                mImpl->remote.erase(guid.g);
                mImpl->remoteReceived.erase(guid.g);
                mImpl->pruneNpcOwner(guid.g, {});
                mImpl->pruneObjectOwner(guid.g, {});
                mImpl->objectWatermarks.erase(guid.g);
                mImpl->doorRequestWatermarks.erase(guid.g);
                std::erase_if(mImpl->doorRequests, [&](const auto& queued) { return queued.sender == guid.g; });
                mImpl->inventories.erase(guid.g);
                mImpl->journals.erase(guid.g); mImpl->journalReceived.erase(guid.g);
                mImpl->dialogues.erase(guid.g); mImpl->dialogueReceived.erase(guid.g);
                mImpl->statistics.erase(guid.g);
                const auto person = mImpl->roster.find(guid.g);
                if (person != mImpl->roster.end())
                {
                    mImpl->pushEvent({InteractionEvent::Kind::Left, guid.g, person->second, {}});
                    mImpl->roster.erase(person);
                }
                mImpl->chatSequences.erase(guid.g);
                mImpl->muted.erase(guid.g);
            }
            continue;
        }
        PlayerSnapshot value;
        if (!readSnapshot(input, value)) continue;
        const auto old = mImpl->remote.find(guid.g);
        if (old == mImpl->remote.end() || old->second.sequence < value.sequence)
        {
            // A resumed presence must not make NPC data from a previous lease fresh again.
            if (old != mImpl->remote.end() && !isRemotePlayerFresh(guid.g))
                mImpl->pruneNpcOwner(guid.g, {});
            if (old != mImpl->remote.end() && old->second.cell != value.cell)
            {
                mImpl->pruneNpcOwner(guid.g, value.cell);
                mImpl->pruneObjectOwner(guid.g, value.cell);
                const auto dialogue = mImpl->dialogues.find(guid.g);
                if (dialogue != mImpl->dialogues.end() && !npcCellInScope(value.cell, dialogue->second.values.cell))
                    mImpl->dialogueReceived.erase(guid.g);
            }
            if (value.cell.kind == CellKind::Unavailable) mImpl->journalReceived.erase(guid.g);
            mImpl->remote.insert_or_assign(guid.g, std::move(value));
            mImpl->remoteReceived.insert_or_assign(guid.g, std::chrono::steady_clock::now());
        }
    }
    const auto now = std::chrono::steady_clock::now();
    if (mImpl->transfer && !transferSettled(mImpl->transfer->status) && worldReplayReady()
        && now - mImpl->lastTransferQuery >= std::chrono::seconds(2))
    {
        RakNet::BitStream query;
        if (writeTransfer(query, mImpl->peer->GetMyGUID(), TransferStatus::Query, mImpl->transfer->request))
            mImpl->peer->Send(&query, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, mImpl->server, false);
        mImpl->lastTransferQuery = now;
    }
    mImpl->npcExpired += expireNpcCache(mImpl->npcs, mImpl->npcReceived, now);
    if (mImpl->pendingCombatClaim && now - mImpl->lastCombatClaim >= npcAuthorityTimeout)
    {
        mImpl->pendingCombatClaim.reset();
        mImpl->pendingCombatHit = {};
    }
    std::erase_if(mImpl->provisionalNpcSeeds, [&](const auto& entry) {
        const auto batch = mImpl->npcs.find({localPlayerId(), entry.first});
        return batch == mImpl->npcs.end() || batch->second.sequence != entry.second;
    });
    if (mImpl->awaitingCombatConfirmation
        && (now - mImpl->lastCombatClaim >= npcAuthorityTimeout
            || mImpl->publishedCell != mImpl->awaitingCombatConfirmation->claim.cell))
        mImpl->awaitingCombatConfirmation.reset();
    std::erase_if(mImpl->objectSentAt, [&](const auto& entry) { return !objectLocalGrantFresh(entry.second.second, now); });
    std::erase_if(mImpl->objectGrantedAt, [&](const auto& entry) { return !objectLocalGrantFresh(entry.second, now); });
    std::erase_if(mImpl->objects, [&](const auto& entry) {
        const auto stamp = mImpl->objectReceived.find(entry.first);
        if (stamp != mImpl->objectReceived.end() && objectLeaseFresh(stamp->second, now)) return false;
        if (isLocalPlayer(entry.first.first)) mImpl->objectGrantedAt.erase(entry.first.second);
        ++mImpl->objectExpired;
        mImpl->objectReceived.erase(entry.first); return true;
    });
    if (mImpl->peer->GetConnectionState(mImpl->server) != RakNet::IS_CONNECTED)
    {
        mImpl->connected = false;
        disconnect();
        return false;
    }
    return true;
}

namespace
{
    int runRenderPeer(unsigned short port, const std::filesystem::path& manifestPath)
    {
        std::ifstream input(manifestPath);
        mwmp::ClientManifest manifest;
        std::string line;
        while (std::getline(input, line))
        {
            const auto sep = line.find('\t');
            std::uint32_t crc{};
            if (sep == std::string::npos || !parseNumber(std::string_view(line).substr(sep + 1), crc)) return 30;
            manifest.emplace_back(line.substr(0, sep), crc);
        }
        mwmp::ClientSession session;
        if (session.connect(port, manifest, "RenderPeer") != 0) return 31;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(70);
        auto next = std::chrono::steady_clock::now();
        auto seenAt = deadline;
        bool seen = false;
        unsigned sent = 0;
        mwmp::PlayerAppearance appearance;
        std::array<std::string, 19> fixtureEquipment{};
        mwmp::PlayerMotion motion;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (!session.poll()) return 32;
            const auto now = std::chrono::steady_clock::now();
            if (now >= next)
            {
                ++sent;
                if (seen)
                {
                    const auto age = now - seenAt;
                    motion.group = age < std::chrono::seconds(2) ? mwmp::MotionGroup::Idle : mwmp::MotionGroup::WalkForward;
                    appearance.equipment = (age >= std::chrono::seconds(2) && age < std::chrono::seconds(4))
                        ? fixtureEquipment : std::array<std::string, 19>{};
                }
                motion.headYaw = 0.15f;
                auto cell = mwmp::PlayerCell::interior("MT-render-validation");
                if (seen)
                {
                    const auto age = now - seenAt;
                    if (age >= std::chrono::seconds(6) && age < std::chrono::seconds(8))
                        cell = mwmp::PlayerCell::interior("MT-render-other");
                    else if (age >= std::chrono::seconds(10))
                        cell = mwmp::PlayerCell::exterior("sys::default",
                            age >= std::chrono::seconds(12) && age < std::chrono::seconds(14) ? 5 : 1, 0);
                }
                if (!session.publishSnapshot(cell, {100.f + static_cast<float>(sent), 20.f, 0.f},
                                             {0.f, 0.f, 1.f}, appearance, motion)) return 33;
                next = now + std::chrono::milliseconds(100);
            }
            for (const auto& [id, state] : session.remoteSnapshots())
            {
                if (!seen && state.cell == mwmp::PlayerCell::interior("MT-render-validation") && state.sequence >= 2 && !state.appearance.race.empty())
                {
                    seen = true;
                    seenAt = now;
                    appearance = state.appearance;
                    fixtureEquipment = appearance.equipment;
                    appearance.equipment.fill({});
                    std::cout << "MT_RENDER_PEER_SAW_ENGINE" << std::endl;
                }
            }
            if (seen && now - seenAt > std::chrono::seconds(16))
            {
                session.disconnect();
                return 0;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::cerr << ("MT_RENDER_PEER_TIMEOUT seen=" + std::to_string(seen)
            + " roster=" + std::to_string(session.roster().size())
            + " remote=" + std::to_string(session.remoteSnapshots().size()) + "\n") << std::flush;
        return 34;
    }

    mwmp::StatisticsValues statisticsFixture(bool first, unsigned stage)
    {
        mwmp::StatisticsValues v;
        v.level = (first ? 4u : 7u) + stage;
        v.levelProgress = stage * 2;
        v.dead = stage == 2;
        const float initial = first ? 90.f : 120.f;
        v.dynamics = {{{initial, 5.f, stage == 2 ? 0.f : initial - 10.f * stage},
                       {80.f, 10.f, 60.f - 5.f * stage}, {100.f, -5.f, 20.f - 20.f * stage}}};
        for (unsigned i = 0; i < v.attributes.size(); ++i)
            v.attributes[i] = {true, 30.f + static_cast<float>(i + stage), 2.f, 1.f, 0.f};
        for (unsigned i = 0; i < v.skills.size(); ++i)
            v.skills[i] = {true, 10.f + static_cast<float>(i + stage), -1.f, 0.f, 0.25f * stage};
        return v;
    }

    bool statisticsCodecTest()
    {
        const mwmp::PlayerStatistics source{1, statisticsFixture(true, 1)};
        RakNet::BitStream packet;
        if (!mwmp::writeStatistics(packet, RakNet::RakNetGUID{}, source)) return false;
        unsigned char type{};
        RakNet::RakNetGUID guid;
        mwmp::PlayerStatistics decoded;
        if (!packet.Read(type) || type != ID_MT_PLAYER_STATISTICS || !packet.Read(guid)
            || !mwmp::readStatistics(packet, decoded) || decoded.revision != 1 || decoded.values != source.values)
            return false;
        auto invalid = source;
        invalid.values.dynamics[0].current = std::numeric_limits<float>::quiet_NaN();
        RakNet::BitStream rejected;
        if (mwmp::writeStatistics(rejected, RakNet::RakNetGUID{}, invalid)) return false;
        invalid = source;
        invalid.values.level = 0;
        if (mwmp::writeStatistics(rejected, RakNet::RakNetGUID{}, invalid)) return false;
        RakNet::BitStream truncated(packet.GetData(), packet.GetNumberOfBytesUsed() - 1, false);
        if (!truncated.Read(type) || !truncated.Read(guid) || mwmp::readStatistics(truncated, decoded)) return false;
        return decoded.revision == 1 && decoded.values == source.values;
    }

    bool cellCodecTest()
    {
        const auto room = mwmp::PlayerCell::interior("MT-Room");
        const auto outside = mwmp::PlayerCell::exterior("SYS::DEFAULT", -1, 2);
        for (const auto& cell : {room, outside, mwmp::PlayerCell{}})
        {
            RakNet::BitStream bits;
            mwmp::writeCell(bits, cell);
            mwmp::PlayerCell decoded;
            if (!mwmp::readCell(bits, decoded) || decoded != cell || bits.GetNumberOfUnreadBits() != 0)
                return false;
        }
        auto invalid = room;
        invalid.x = 1;
        RakNet::BitStream malformed;
        mwmp::writeCell(malformed, invalid);
        auto unchanged = outside;
        if (mwmp::readCell(malformed, unchanged) || unchanged != outside) return false;
        invalid = room;
        invalid.kind = static_cast<mwmp::CellKind>(255);
        RakNet::BitStream unknown;
        mwmp::writeCell(unknown, invalid);
        if (mwmp::readCell(unknown, unchanged)) return false;
        const mwmp::CellVisibility context{outside, {mwmp::PlayerCell::exterior("sys::default", 0, 2)}};
        return context.visible(outside) && context.visible(mwmp::PlayerCell::exterior("sys::default", 0, 2))
            && !context.visible(room) && !context.visible(mwmp::PlayerCell::exterior("other", 0, 2))
            && !context.visible(mwmp::PlayerCell::exterior("sys::default", 5, 2))
            && mwmp::CellVisibility{room, {}}.visible(mwmp::PlayerCell::interior("mt-room"));
    }

    bool interactionCodecTest()
    {
        const mwmp::PlayerIdentity identity{3, "SnapshotA"};
        const mwmp::PlayerChat message{1, "Hello from test"};
        RakNet::BitStream presence, chat;
        if (!mwmp::writePresence(presence, RakNet::RakNetGUID{}, identity)
            || !mwmp::writeChat(chat, RakNet::RakNetGUID{}, message)) return false;
        unsigned char type{};
        RakNet::RakNetGUID guid;
        mwmp::PlayerIdentity decodedIdentity;
        mwmp::PlayerChat decodedChat;
        if (!presence.Read(type) || type != ID_MT_PLAYER_PRESENCE || !presence.Read(guid)
            || !mwmp::readPresence(presence, decodedIdentity) || decodedIdentity != identity
            || !chat.Read(type) || type != ID_MT_PLAYER_CHAT || !chat.Read(guid)
            || !mwmp::readChat(chat, decodedChat) || decodedChat.sequence != message.sequence
            || decodedChat.text != message.text) return false;
        RakNet::BitStream rejected;
        if (mwmp::writeChat(rejected, RakNet::RakNetGUID{}, {1, "bad\nline"})
            || mwmp::writeChat(rejected, RakNet::RakNetGUID{}, {1, std::string(257, 'x')})
            || mwmp::writeChat(rejected, RakNet::RakNetGUID{}, {0, "test"})
            || mwmp::writePresence(rejected, RakNet::RakNetGUID{}, {0, "bad#name"})) return false;
        return mwmp::validChatText("\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82")
            && !mwmp::validChatText("\xc0\xaf")
            && mwmp::safePlayerName("bad#name", 4) == "Player 4";
    }

    // Exercise reuse of the same session object, including its counters and caches.
    int runSessionProbe(unsigned short port)
    {
        mwmp::ClientSession session;
        const mwmp::ClientManifest manifest{{"MT-test.esm", 3421780262u}};
        const auto clean = [&] {
            return !session.isConnected() && !session.poll() && session.roster().empty() && session.npcSnapshots().empty() && session.objectSnapshots().empty()
                && session.objectBindingSummary() == mwmp::ObjectBindingSummary{}
                && session.remoteSnapshots().empty() && session.remoteInventories().empty()
                && session.remoteStatistics().empty() && session.acknowledgedInventory().revision == 0
                && session.acknowledgedStatistics().revision == 0 && session.takeInteractionEvents().empty()
                && !session.worldReplayReady() && !session.worldWasRecovered() && session.cellProgress().empty()
                && session.regionalWeather().empty() && !session.sharedWorld().revision && !session.sharedGlobals().revision
                && session.playerSnapshotsSuppressed() == 0 && !session.sendChat("offline");
        };
        if (!clean() || session.reconnect() == 0 || session.canReconnect()
            || session.uiState() != mwmp::SessionUiState::Offline) return 40;
        const auto initialGeneration = session.sessionGeneration();
        for (unsigned round = 0; round < 3; ++round)
        {
            const int result = round == 0 ? session.connect(port, manifest, "SessionProbe") : session.reconnect();
            if (result != 0 || !session.isConnected() || session.sessionGeneration() != initialGeneration + round + 1) return 41;
            if (session.uiState() != mwmp::SessionUiState::WaitingForPresence || session.canReconnect()) return 96;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            bool ready = false, chatSent = false, ownChat = false;
            unsigned joins = 0;
            const auto items = mwmp::InventoryItems{{"mt-session-item", 1u}};
            const auto stats = statisticsFixture(true, 0);
            if (!session.publishSnapshot(mwmp::PlayerCell::interior("MT-session-probe"), {1.f, 2.f, 3.f},
                    {0.f, 0.f, 0.f}) || !session.publishInventory(items) || !session.publishStatistics(stats))
                return 42;
            while (std::chrono::steady_clock::now() < deadline)
            {
                if (!session.poll()) return 43;
                const auto& roster = session.roster();
                if (roster.size() == 1 && roster.begin()->second.name == "SessionProbe")
                {
                    if (!chatSent) chatSent = session.sendChat("Session check");
                }
                for (const auto& event : session.takeInteractionEvents())
                {
                    using Kind = mwmp::ClientSession::InteractionEvent::Kind;
                    if (event.kind == Kind::Joined && event.identity.name == "SessionProbe") ++joins;
                    if (event.kind == Kind::Chat && event.identity.name == "SessionProbe"
                        && event.text == "Session check") ownChat = true;
                }
                if (session.worldReplayReady() && roster.size() == 1 && joins == 1 && ownChat
                    && session.acknowledgedInventory().revision == 1 && session.acknowledgedInventory().items == items
                    && session.acknowledgedStatistics().revision == 1 && session.acknowledgedStatistics().values == stats
                    && session.remoteSnapshots().empty() && session.remoteInventories().empty()
                    && session.remoteStatistics().empty())
                {
                    ready = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if (!ready || session.uiState() != mwmp::SessionUiState::Ready) return 44;
            const auto before = session.playerSnapshotsSuppressed();
            for (unsigned repeat = 0; repeat < 3; ++repeat)
                if (!session.publishSnapshot(mwmp::PlayerCell::interior("MT-session-probe"), {1.f, 2.f, 3.f},
                        {0.f, 0.f, 0.f})) return 91;
            if (session.playerSnapshotsSuppressed() <= before) return 92;
            session.disconnect();
            session.disconnect();
            if (!clean() || !session.canReconnect() || session.uiState() != mwmp::SessionUiState::Offline) return 45;
            if (round == 0)
            {
                // A failed attempt must not retain transport or overwrite the last successful destination.
                if (session.connect(port, {{"MT-test.esm", 54321u}}, "RejectedSession") != 6 || !clean()
                    || session.sessionGeneration() != initialGeneration + 1)
                    return 46;
            }
        }
        std::cout << "MT_PLAYER_TRAFFIC_SESSION_OK" << std::endl;
        std::cout << "MT_MULTIPLAYER_UI_SESSION_OK" << std::endl;
        std::cout << "MT_SESSION_GENERATION_OK" << std::endl;
        std::cout << "MT_SESSION_RECONNECT_OK" << std::endl;
        return 0;
    }

    // Real transport soak test. A stable publisher stays connected while another
    // process repeatedly joins, exercises synchronization and disconnects.
    int runLongSessionProbe(unsigned short port, bool host, const std::string& address)
    {
        using namespace mwmp;
        using namespace std::chrono;
        ClientSession session;
        const ClientManifest manifest{{"MT-test.esm", 3421780262u}};
        const auto room = PlayerCell::interior("mt-long-session");
        const auto name = host ? "LongHost" : "LongGuest";
        static_assert(serverAddressSelfTest());
        if (!validServerAddress(address)) return 1;
        const unsigned rounds = host ? 1 : 5;
        unsigned joins = 0, leaves = 0;
        for (unsigned round = 0; round < rounds; ++round)
        {
            if ((round ? session.reconnect() : session.connect(port, manifest, name, address)) != 0
                || session.sessionGeneration() != round + 1 || session.serverAddress() != address
                || session.serverPort() != port) return 97;
            const auto start = steady_clock::now();
            const auto deadline = start + seconds(host ? 105 : 12);
            unsigned sent = 0, remoteUpdates = 0;
            std::uint32_t lastRemoteSequence = 0;
            std::uint64_t lastWorldRevision = 0;
            unsigned worldUpdates = 0;
            bool inventoryAck = false;
            while (steady_clock::now() < deadline)
            {
                if (!session.poll()) return 98;
                const auto now = steady_clock::now();
                const auto elapsed = duration<float>(now - start).count();
                if (session.roster().size() > 2 || session.remoteSnapshots().size() > 1
                    || session.remoteInventories().size() > 1) return 99;
                if (!session.publishSnapshot(room, {static_cast<float>(sent % 100), host ? 0.f : 10.f, 0.f}, {}))
                    return 100;
                ++sent;
                if (session.worldReplayReady())
                {
                    if (host && !session.publishWorld({20, 6.f + elapsed / 60.f, 30.f, 1, 2, 0.25f}))
                        return 101;
                    if (!session.publishInventory({{"mt-long-fixture", 1u + round}})) return 102;
                }
                if (session.acknowledgedInventory().items == InventoryItems{{"mt-long-fixture", 1u + round}})
                    inventoryAck = true;
                const auto& world = session.sharedWorld();
                if (world.revision < lastWorldRevision) return 103;
                if (world.revision > lastWorldRevision)
                {
                    ++worldUpdates;
                    lastWorldRevision = world.revision;
                }
                for (const auto& event : session.takeInteractionEvents())
                {
                    using Kind = ClientSession::InteractionEvent::Kind;
                    if (event.identity.name != (host ? "LongGuest" : "LongHost")) continue;
                    if (event.kind == Kind::Joined) { ++joins; lastRemoteSequence = 0; }
                    if (event.kind == Kind::Left) { ++leaves; lastRemoteSequence = 0; }
                }
                for (const auto& [id, state] : session.remoteSnapshots())
                    if (state.cell == room && state.sequence > lastRemoteSequence)
                    {
                        lastRemoteSequence = state.sequence;
                        ++remoteUpdates;
                    }
                std::this_thread::sleep_for(milliseconds(100));
            }
            if (!session.worldReplayReady() || !inventoryAck || remoteUpdates < 10 || worldUpdates < 5
                || sent < (host ? 500u : 50u))
            {
                std::cerr << "MT_LONG_SESSION_INCOMPLETE sent=" << sent << " remoteUpdates=" << remoteUpdates
                    << " worldUpdates=" << worldUpdates << " inventoryAck=" << inventoryAck << std::endl;
                return 104;
            }
            if (host && (joins != 5 || leaves != 5 || session.roster().size() != 1
                    || !session.remoteSnapshots().empty() || !session.remoteInventories().empty()))
            {
                std::cerr << "MT_LONG_SESSION_LIFECYCLE joins=" << joins << " leaves=" << leaves
                    << " roster=" << session.roster().size() << std::endl;
                return 105;
            }
            session.disconnect();
            if (session.isConnected() || !session.roster().empty() || !session.remoteSnapshots().empty()
                || !session.remoteInventories().empty() || session.worldReplayReady()) return 106;
            std::cout << "MT_LONG_SESSION_ROUND_OK " << name << " round=" << round + 1
                << " sent=" << sent << " remoteUpdates=" << remoteUpdates
                << " worldUpdates=" << worldUpdates << std::endl;
            if (round + 1 < rounds)
            {
                if (session.connect(port, manifest, name, "0.0.0.0") != 1
                    || session.isConnected() || session.serverAddress() != address
                    || session.serverPort() != port || !session.canReconnect()) return 107;
                std::this_thread::sleep_for(seconds(1));
            }
        }
        std::cout << "MT_LONG_SESSION_OK " << name << " rounds=" << rounds << std::endl;
        return 0;
    }

    bool npcBindingTest()
    {
        using namespace mwmp;
        const auto room = PlayerCell::interior("MT-probe-cell");
        NpcBindingIndex<int> index;
        index.add(0, 42, "MT-NPC-fixture", 7);
        index.add(1, 42, "mt-npc-fixture", 8);
        index.add(0, 43, "other", 9);
        index.add(0, 44, "duplicate", 10);
        index.add(0, 44, "duplicate", 11);
        index.add(-1, 45, "generated", 12);
        NpcBatch batch{1, room, {
            {0, 42, "mt-npc-fixture"}, {1, 42, "mt-npc-fixture"},
            {0, 43, "wrong"}, {0, 44, "duplicate"}, {0, 45, "generated"}
        }};
        std::vector<int> handles;
        const auto visitor = [&](int handle, const NpcState&) { handles.push_back(handle); };
        const auto result = bindNpcBatch(room, batch, index, visitor);
        if (result != NpcBindingSummary{2, 1, 1, 1} || handles != std::vector<int>{7, 8}) return false;
        const RequestedStaticRefs requested(batch.actors);
        NpcBindingIndex<int> filtered;
        const auto add = [&](int file, unsigned ref, std::string_view base, int handle) {
            if (requested.contains(file, ref)) filtered.add(file, ref, base, handle);
        };
        add(0, 42, "MT-NPC-fixture", 7);
        add(1, 42, "mt-npc-fixture", 8);
        add(0, 43, "other", 9);
        add(0, 44, "duplicate", 10);
        add(0, 44, "duplicate", 11);
        add(-1, 45, "generated", 12);
        add(0, 123, "unrequested", 13);
        handles.clear();
        if (bindNpcBatch(room, batch, filtered, visitor) != result || handles != std::vector<int>{7, 8}) return false;
        handles.clear();
        return bindNpcBatch(PlayerCell::interior("other"), batch, index, visitor) == NpcBindingSummary{}
            && bindNpcBatch({}, batch, index, visitor) == NpcBindingSummary{} && handles.empty();
    }

    bool playerCombatSnapshotCodecTest()
    {
        using namespace mwmp;
        PlayerSnapshot original;
        original.sequence = 1;
        original.cell = PlayerCell::interior("fixture");
        original.motion.combat = {true, "weapononehand", "start", "stop", 0.25f, 1.f};
        RakNet::BitStream packet;
        if (!writeSnapshot(packet, RakNet::RakNetGUID{}, original)) return false;
        unsigned char type{}; RakNet::RakNetGUID sender;
        PlayerSnapshot result;
        if (!packet.Read(type) || type != ID_MT_PLAYER_SNAPSHOT || !packet.Read(sender)
            || !readSnapshot(packet, result) || result.sequence != original.sequence
            || !samePlayerSnapshotState(original, result)) return false;
        original.motion.combat.group = "unknown";
        RakNet::BitStream invalid;
        if (writeSnapshot(invalid, RakNet::RakNetGUID{}, original)) return false;
        original.motion.combat = {};
        RakNet::BitStream idle;
        return writeSnapshot(idle, RakNet::RakNetGUID{}, original);
    }

    bool npcCombatClaimCodecTest()
    {
        using namespace mwmp;
        const NpcCombatClaim claim{1, 2, PlayerCell::interior("test"), 0, 7, "fixture"};
        for (unsigned mode = 0; mode < 3; ++mode)
        {
            RakNet::BitStream packet;
            const std::uint32_t seed = mode ? 17 : 0;
            if (!writeNpcCombatClaim(packet, RakNet::RakNetGUID{}, claim, seed, mode == 2)) return false;
            unsigned char type{}; RakNet::RakNetGUID sender; NpcCombatClaim decoded; std::uint32_t actual{};
            CombatMessage decodedMode{};
            if (!packet.Read(type) || type != ID_MT_NPC_COMBAT
                || !packet.Read(sender) || !readCombatMessage(packet, decodedMode)
                || decodedMode != static_cast<CombatMessage>(mode) || !readNpcCombatClaim(packet, decoded, actual)
                || decoded != claim || actual != seed) return false;
        }
        RakNet::BitStream invalid, invalidMode;
        invalidMode.Write(static_cast<std::uint8_t>(255));
        CombatMessage decodedMode{};
        return !writeNpcCombatClaim(invalid, RakNet::RakNetGUID{}, claim, 0, true)
            && !readCombatMessage(invalidMode, decodedMode);
    }

    bool npcTransformTest()
    {
        using namespace mwmp;
        const auto room = PlayerCell::interior("test");
        NpcTransform current{{0.f, 0.f, 0.f}, {0.f, 0.f, 3.13f}};
        NpcState target{0, 1, "test", {100.f, 0.f, 0.f}, {0.f, 0.f, -3.13f}};
        auto step = correctNpcTransform(room, current, target, 0.1f);
        if (!step || step->position[0] <= 0.f || step->position[0] >= 100.f
            || std::abs(npcAngleDelta(current.rotation[2], step->rotation[2])) > 0.024f) return false;
        const auto half = correctNpcTransform(room, current, target, 0.05f);
        if (!half || half->position[0] <= 0.f || half->position[0] >= step->position[0]) return false;
        const auto twice = correctNpcTransform(room, *half, target, 0.05f);
        if (!twice || std::abs(twice->position[0] - step->position[0]) > 0.01f) return false;
        for (int i = 0; i < 20; ++i)
        {
            step = correctNpcTransform(room, *step, target, 0.1f);
            if (!step) return false;
        }
        if (step->position != target.position || std::abs(npcAngleDelta(step->rotation[2], target.rotation[2])) > 0.001f)
            return false;
        target.position[0] = 2000.f;
        step = correctNpcTransform(room, current, target, 0.1f);
        if (!step || step->position != target.position) return false;
        target.position[0] = 8192.f;
        if (correctNpcTransform(PlayerCell::exterior("sys::default", 0, 0), current, target, 0.1f)) return false;
        if (!npcPositionInCell(PlayerCell::exterior("sys::default", -1, -1), {-1.f, -8192.f, 0.f})) return false;
        target.position[0] = std::numeric_limits<float>::quiet_NaN();
        return !correctNpcTransform(room, current, target, 0.1f)
            && !correctNpcTransform(room, current, target, 0.f);
    }

    bool npcAnimationCodecTest()
    {
        using namespace mwmp;
        const auto room = PlayerCell::interior("test");
        NpcBatch batch{1, room, {{0, 42, "fixture", {}, {}, MotionGroup::SwimRunForward, 1.75f}}};
        RakNet::BitStream packet;
        if (!writeNpcBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{};
        RakNet::RakNetGUID guid;
        NpcBatch decoded;
        if (!packet.Read(type) || type != ID_MT_NPC_SNAPSHOT || !packet.Read(guid)
            || !readNpcBatch(packet, decoded) || decoded.actors != batch.actors) return false;
        RakNet::BitStream rejected;
        batch.actors.front().motionSpeed = std::numeric_limits<float>::quiet_NaN();
        if (writeNpcBatch(rejected, RakNet::RakNetGUID{}, batch)) return false;
        batch.actors.front().motionSpeed = 4.1f;
        if (writeNpcBatch(rejected, RakNet::RakNetGUID{}, batch)) return false;
        batch.actors.front().motionSpeed = 0.0f;
        if (writeNpcBatch(rejected, RakNet::RakNetGUID{}, batch)) return false;
        batch.actors.front().motionSpeed = 1.f;
        batch.actors.front().motion = MotionGroup::Count;
        return !writeNpcBatch(rejected, RakNet::RakNetGUID{}, batch);
    }

    bool npcLifecycleTest()
    {
        using namespace mwmp;
        const auto room = PlayerCell::interior("test");
        NpcBatch batch{1, room, {{-1, 42, "generated"}, {0, 42, "static"}}, true};
        RakNet::BitStream packet;
        if (!writeNpcBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{};
        RakNet::RakNetGUID guid;
        NpcBatch decoded;
        if (!packet.Read(type) || type != ID_MT_NPC_SNAPSHOT || !packet.Read(guid)
            || !readNpcBatch(packet, decoded) || !decoded.complete || decoded.actors != batch.actors) return false;
        if (!findGeneratedNpc(decoded, 42) || removeGeneratedReplica(decoded, 42, "GENERATED")
            || !removeGeneratedReplica(decoded, 42, "different")) return false;
        decoded.actors.erase(decoded.actors.begin());
        decoded.complete = false;
        if (removeGeneratedReplica(decoded, 42, "generated")) return false;
        decoded.complete = true;
        if (!removeGeneratedReplica(decoded, 42, "generated") || findGeneratedNpc(decoded, 42)) return false;
        batch.cell = PlayerCell::exterior("sys::default", 0, 0);
        return !validNpcBatch(batch);
    }

    mwmp::NpcStatistics npcStatisticsFixture()
    {
        mwmp::NpcStatistics stats;
        stats.present = true;
        stats.level = 8;
        stats.dynamics = {{{120.f, 10.f, 100.f}, {80.f, 5.f, 45.f}, {200.f, -5.f, -12.f}}};
        stats.attributes[0] = {true, 40.f, 5.f, 2.f, 0.f};
        stats.attributes[7] = {true, 30.f, -2.f, 1.f, 0.f};
        return stats;
    }

    bool npcStatisticsTest()
    {
        using namespace mwmp;
        auto stats = npcStatisticsFixture();
        NpcBatch batch{1, PlayerCell::interior("test"), {{0, 42, "fixture", {}, {}, MotionGroup::Idle, 1.f, stats}}, true};
        RakNet::BitStream packet;
        if (!writeNpcBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{};
        RakNet::RakNetGUID guid;
        NpcBatch decoded;
        if (!packet.Read(type) || type != ID_MT_NPC_SNAPSHOT || !packet.Read(guid)
            || !readNpcBatch(packet, decoded) || decoded.actors != batch.actors) return false;
        stats.dead = true;
        if (validNpcStatistics(stats)) return false;
        stats.dynamics[0].current = 0.f;
        if (!validNpcStatistics(stats)) return false;
        stats.dead = false;
        if (validNpcStatistics(stats)) return false;
        stats = npcStatisticsFixture();
        stats.attributes[0].damage = std::numeric_limits<float>::quiet_NaN();
        if (validNpcStatistics(stats)) return false;
        stats = npcStatisticsFixture();
        stats.dynamics[1].current = -1.f;
        if (validNpcStatistics(stats)) return false;
        stats = npcStatisticsFixture();
        stats.level = 0;
        if (validNpcStatistics(stats)) return false;
        // Full-size population with statistics must fit the transport cap.
        batch.actors.clear();
        for (unsigned i = 1; i <= maxNpcStates; ++i)
        {
            NpcState actor{0, i, std::string(128, 'a'), {}, {}, MotionGroup::Idle, 1.f, npcStatisticsFixture()};
            batch.actors.push_back(actor);
        }
        RakNet::BitStream full;
        return writeNpcBatch(full, RakNet::RakNetGUID{}, batch)
            && full.GetNumberOfBytesUsed() <= maxNpcPacketBytes;
    }

    bool npcTargetCodecTest()
    {
        using namespace mwmp;
        NpcState actor{0, 42, "fixture", {}, {}, MotionGroup::Idle, 1.f, npcStatisticsFixture()};
        actor.combat.engaged = true;
        actor.targetPlayer = 10;
        NpcBatch batch{1, PlayerCell::interior("test"), {actor}, true};
        RakNet::BitStream packet;
        if (!writeNpcBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID sender;
        NpcBatch decoded;
        if (!packet.Read(type) || type != ID_MT_NPC_SNAPSHOT || !packet.Read(sender)
            || !readNpcBatch(packet, decoded) || decoded.actors != batch.actors) return false;
        auto cleared = batch; cleared.actors.front().targetPlayer = 0;
        if (!npcBatchDue(batch, cleared, {}, {})) return false;
        batch.actors.front().combat.engaged = false;
        RakNet::BitStream invalid;
        if (writeNpcBatch(invalid, RakNet::RakNetGUID{}, batch)) return false;
        batch.actors.front().combat.engaged = true;
        batch.actors.front().statistics.dead = true;
        batch.actors.front().statistics.dynamics[0].current = 0.f;
        return !writeNpcBatch(invalid, RakNet::RakNetGUID{}, batch) && npcTargetPolicySelfTest();
    }

    bool npcCombatTest()
    {
        using namespace mwmp;
        NpcCombat visual{true, "spellcast", "self start", "self stop", 0.25f, 1.5f};
        NpcBatch batch{1, PlayerCell::interior("test"), {{0, 42, "fixture", {}, {}, MotionGroup::Idle, 1.f, {}, visual}}};
        RakNet::BitStream packet;
        if (!writeNpcBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{};
        RakNet::RakNetGUID guid;
        NpcBatch decoded;
        if (!packet.Read(type) || type != ID_MT_NPC_SNAPSHOT || !packet.Read(guid)
            || !readNpcBatch(packet, decoded) || decoded.actors != batch.actors) return false;
        if (newCombatSegment(visual, visual)) return false;
        auto next = visual;
        next.phase = 0.75f;
        if (newCombatSegment(visual, next) || !newCombatSegment(next, visual)) return false;
        next.group = "arbitraryscript";
        if (validNpcCombat(next)) return false;
        next = visual; next.start = "arbitrary key";
        if (validNpcCombat(next)) return false;
        next = visual; next.phase = std::numeric_limits<float>::quiet_NaN();
        return !validNpcCombat(next);
    }

    bool npcCellScopeTest()
    {
        using namespace mwmp;
        const auto a = PlayerCell::exterior("sys::default", -2, 5);
        const auto b = PlayerCell::exterior("sys::default", -1, 5);
        if (!npcCellInScope(a, a) || !npcCellInScope(a, b)
            || npcCellInScope(a, PlayerCell::exterior("sys::default", 0, 5))
            || npcCellInScope(a, PlayerCell::exterior("other", -1, 5))
            || npcCellInScope(a, PlayerCell::interior("test")) || npcCellInScope({}, {})) return false;
        NpcState actor{0, 42, "fixture"};
        NpcBatch source{1, a, {}, true}, destination{2, b, {actor}, true};
        if (!canMigrateNpc(source, destination, actor)) return false;
        source.complete = false;
        if (canMigrateNpc(source, destination, actor)) return false;
        source.complete = true; source.actors.push_back(actor);
        return !canMigrateNpc(source, destination, actor);
    }

    bool npcStabilityTest()
    {
        using namespace mwmp;
        using namespace std::chrono;
        const auto now = steady_clock::time_point{} + seconds(10);
        const auto a = PlayerCell::exterior("sys::default", 0, 0);
        const auto b = PlayerCell::exterior("sys::default", 1, 0);
        NpcState actor{0, 42, "fixture", {10.f, 20.f, 30.f}};
        NpcBatch first{1, a, {actor}, true};
        auto next = first; next.sequence = 2;
        if (npcBatchDue(first, next, now, now + milliseconds(500))
            || !npcBatchDue(first, next, now, now + milliseconds(1000))) return false;
        if (!npcSuppressUnchanged(first, next, 1, now, now + milliseconds(500))
            || npcSuppressUnchanged(first, next, 0, now, now + milliseconds(250))
            || !npcSuppressUnchanged(first, next, 0, now, now + milliseconds(249))
            || npcSuppressUnchanged(first, next, 1, now, now + milliseconds(900))) return false;
        next.complete = false;
        if (!npcBatchDue(first, next, now, now + milliseconds(100))
            || npcSuppressUnchanged(first, next, 1, now, now + milliseconds(100))) return false;
        next = first; next.actors[0].position[0] += 1.f;
        if (!npcBatchDue(first, next, now, now + milliseconds(100))) return false;
        NpcCellClaims claims; claims.add(first);
        if (claims.ambiguous(actor)) return false;
        actor.position[0] = 8200.f;
        NpcBatch other{3, b, {actor}, true};
        claims.add(other);
        if (!claims.ambiguous(actor)) return false;
        if (!validNpcBatch(other)) return false;
        other.actors[0].position[0] = 0.f;
        if (validNpcBatch(other)) return false;
        std::map<int, NpcBatch> values{{1, first}, {2, first}, {3, first}};
        std::map<int, steady_clock::time_point> times{{1, now}, {2, now - seconds(2)}};
        return expireNpcCache(values, times, now) == 2 && values.size() == 1
            && values.contains(1) && times.size() == 1;
    }

    bool objectCodecTest()
    {
        using namespace mwmp;
        ObjectState door{0, 77, "fixture-door", ObjectKind::Door, true, 1, {10.f, 20.f, 30.f}};
        ObjectBatch batch{1, PlayerCell::interior("test"), {door}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects
            || decoded.cell != batch.cell || decoded.sequence != 1 || !decoded.complete) return false;
        batch.objects.push_back(door);
        if (validObjectBatch(batch)) return false;
        batch.objects.pop_back();
        batch.objects[0].scale = std::numeric_limits<float>::quiet_NaN();
        if (validObjectBatch(batch)) return false;
        batch.objects[0] = door; batch.objects[0].contentFile = -1;
        if (validObjectBatch(batch)) return false;
        batch.objects[0] = door; batch.objects[0].kind = static_cast<ObjectKind>(99);
        if (validObjectBatch(batch)) return false;
        batch.objects[0] = door; batch.cell = PlayerCell::exterior("sys::default", 1, 0);
        if (validObjectBatch(batch)) return false;
        batch.cell = PlayerCell::interior("test"); batch.objects.clear();
        for (unsigned i = 1; i <= maxObjectStates; ++i)
        {
            auto object = door; object.reference = i; object.baseId = std::string(128, 'a');
            batch.objects.push_back(std::move(object));
        }
        RakNet::BitStream full;
        return writeObjectBatch(full, RakNet::RakNetGUID{}, batch) && full.GetNumberOfBytesUsed() <= maxObjectPacketBytes;
    }

    bool objectBindingTest()
    {
        using namespace mwmp;
        const auto room = PlayerCell::interior("test");
        ObjectBindingIndex<int> index;
        index.add(0, 77, "FIXTURE", ObjectKind::Door, 1);
        index.add(1, 77, "fixture", ObjectKind::Door, 2);
        index.add(0, 78, "fixture", ObjectKind::Container, 3);
        index.add(0, 79, "fixture", ObjectKind::Activator, 4);
        index.add(0, 79, "fixture", ObjectKind::Activator, 5);
        ObjectState door{0, 77, "fixture", ObjectKind::Door};
        ObjectBatch batch{1, room, {door,
            {1, 77, "fixture", ObjectKind::Door}, {0, 78, "fixture", ObjectKind::Door},
            {0, 79, "fixture", ObjectKind::Activator}, {0, 80, "fixture", ObjectKind::Container}}, true};
        ObjectCellClaims claims; claims.add(batch);
        unsigned visits = 0;
        const auto visit = [&](int handle, const ObjectState& value) {
            ++visits;
            return handle == 2 && value.contentFile == 1;
        };
        const auto summary = bindObjectBatch(room, batch, index, claims, visit);
        if (summary != ObjectBindingSummary{2, 1, 1, 1, 1} || visits != 2) return false;
        const RequestedStaticRefs requested(batch.objects);
        ObjectBindingIndex<int> filtered;
        const auto add = [&](int file, unsigned ref, std::string_view base, ObjectKind kind, int handle) {
            if (requested.contains(file, ref)) filtered.add(file, ref, base, kind, handle);
        };
        add(0, 77, "FIXTURE", ObjectKind::Door, 1);
        add(1, 77, "fixture", ObjectKind::Door, 2);
        add(0, 78, "fixture", ObjectKind::Container, 3);
        add(0, 79, "fixture", ObjectKind::Activator, 4);
        add(0, 79, "fixture", ObjectKind::Activator, 5);
        add(0, 123, "unrequested", ObjectKind::Door, 6);
        visits = 0;
        if (bindObjectBatch(room, batch, filtered, claims, visit) != summary || visits != 2) return false;
        if (bindObjectBatch(PlayerCell::interior("other"), batch, index, claims, visit) != ObjectBindingSummary{}
            || visits != 2) return false;
        auto wrong = door; wrong.baseId = "different";
        if (index.find(wrong).first != ObjectBindingResult::Mismatched) return false;
        auto same = door; same.baseId = "FIXTURE"; same.position[0] = 0.1f;
        if (!sameObjectState(door, same)) return false;
        same.enabled = false;
        if (sameObjectState(door, same)) return false;
        ObjectBatch duplicate{2, PlayerCell::interior("other"), {door}, true};
        claims.add(duplicate);
        const auto conflicted = bindObjectBatch(room, batch, index, claims, visit);
        return conflicted.matched == 1 && conflicted.ambiguous == 2;
    }

    bool doorSnapshotTest()
    {
        using namespace mwmp;
        ObjectState door{0, 77, "fixture", ObjectKind::Door};
        door.door = {true, false, true, 50, DoorMotion::Opening, 0.75f};
        ObjectBatch batch{1, PlayerCell::interior("test"), {door}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects) return false;
        auto invalid = door; invalid.door.angle = 2.f;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = door; invalid.door.teleport = true;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = door; invalid.kind = ObjectKind::Container;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = door; invalid.door.lockLevel = 1000001;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = door; invalid.door.motion = static_cast<DoorMotion>(99);
        if (validObjectState(batch.cell, invalid)) return false;
        auto open = doorStep(0.f, doorMaxAngle, 0.25f);
        auto close = doorStep(doorMaxAngle, 0.f, 0.25f);
        auto idle = doorStep(doorMaxAngle, doorMaxAngle, 0.25f);
        auto exact = doorStep(0.7f, 0.75f, 0.25f);
        return open && *open > 0.f && *open < doorMaxAngle && close && *close < 0.f
            && idle && *idle == 0.f && exact && std::abs(*exact - 0.05f) < 0.0001f
            && !doorStep(0.f, 2.f, 0.25f) && !doorStep(0.f, 1.f, -1.f);
    }

    bool doorRequestTest()
    {
        using namespace mwmp;
        ObjectState door{0, 77, "fixture-door", ObjectKind::Door};
        door.door = {true, false, false, 0, DoorMotion::Opening, 0.f};
        ObjectBatch request{1, PlayerCell::interior("test"), {door}, false};
        RakNet::BitStream packet;
        if (!validDoorRequest(request) || !writeObjectBatch(packet, RakNet::RakNetGUID{}, request, 1024, ID_MT_DOOR_REQUEST)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_DOOR_REQUEST || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || !validDoorRequest(decoded)
            || decoded.cell != request.cell || decoded.objects != request.objects
            || !sameRequestedDoor(door, decoded.objects.front())) return false;
        if (nextDoorMotion(door.door) != DoorMotion::Closing) return false;
        auto motion = door.door;
        motion.motion = DoorMotion::Closing;
        if (nextDoorMotion(motion) != DoorMotion::Opening) return false;
        motion.motion = DoorMotion::Idle; motion.angle = 0.1f;
        if (nextDoorMotion(motion) != DoorMotion::Closing) return false;
        motion.angle = 0.f;
        if (nextDoorMotion(motion) != DoorMotion::Opening) return false;
        auto bad = request; bad.complete = true;
        if (validDoorRequest(bad)) return false;
        bad = request; bad.objects.front().door.locked = true;
        if (validDoorRequest(bad) || sameRequestedDoor(bad.objects.front(), door)) return false;
        bad = request; bad.objects.front().door.teleport = true; bad.objects.front().door.motion = DoorMotion::Idle;
        if (validDoorRequest(bad)) return false;
        bad = request; bad.objects.front().door.motion = DoorMotion::Idle;
        if (validDoorRequest(bad)) return false;
        bad = request; bad.objects.front().reference = 78;
        if (sameRequestedDoor(door, bad.objects.front())) return false;
        bad = request; bad.objects.push_back(door);
        return !validDoorRequest(bad);
    }

    bool containerSnapshotTest()
    {
        using namespace mwmp;
        ObjectState chest{0, 88, "fixture-chest", ObjectKind::Container};
        chest.container = {true, {{"fixture-a", 5}, {"fixture-b", 2}}};
        ObjectBatch batch{1, PlayerCell::interior("test"), {chest}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects) return false;
        const ContainerSnapshot next{true, {{"fixture-a", 2}, {"fixture-c", 4}}};
        const auto plan = planContainerDelta(chest.container, next);
        if (!plan || *plan != ContainerDelta{{"fixture-a", -3}, {"fixture-b", -2}, {"fixture-c", 4}}) return false;
        const auto repeated = planContainerDelta(next, next);
        if (!repeated || !repeated->empty() || planContainerDelta(next, {})) return false;
        const auto empty = planContainerDelta(next, {true, {}});
        if (!empty || empty->size() != 2) return false;
        auto invalid = chest; invalid.container.present = false;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = chest; invalid.container.items["bad"] = 0;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = chest; invalid.kind = ObjectKind::Door;
        if (validObjectState(batch.cell, invalid)) return false;
        invalid = chest; invalid.container.items["BAD"] = 1;
        if (validObjectState(batch.cell, invalid)) return false;
        batch.objects.clear();
        for (unsigned i = 1; i <= 5; ++i)
        {
            auto record = chest; record.reference = i; record.container.items.clear();
            for (unsigned j = 0; j < maxContainerEntries; ++j)
                record.container.items.emplace(std::string(127, 'a') + static_cast<char>('a' + j), 1);
            batch.objects.push_back(record);
        }
        return !validObjectBatch(batch);
    }

    bool gameplayItemCodecTest()
    {
        using namespace mwmp;
        const auto room = PlayerCell::interior("mt-gameplay");
        ObjectState chest{0, 88, "fixture-chest", ObjectKind::Container};
        chest.container = {true, {{"fixture-book", 2}, {"fixture-shirt", 1}}};
        const ObjectState book{0, 89, "fixture-book", ObjectKind::GroundItem};
        const ObjectState clothing{-1, 90, "fixture-shirt", ObjectKind::GroundItem, true, 2};
        const ObjectBatch batch{1, room, {chest, book, clothing}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects) return false;
        const ContainerSnapshot next{true, {{"fixture-book", 1}, {"fixture-shirt", 2}}};
        const auto delta = planContainerDelta(chest.container, next);
        return delta && *delta == ContainerDelta{{"fixture-book", -1}, {"fixture-shirt", 1}};
    }

    bool groundItemTest()
    {
        using namespace mwmp;
        const auto cell = PlayerCell::interior("test");
        ObjectState placed{0, 99, "fixture-item", ObjectKind::GroundItem};
        ObjectState taken = placed; taken.count = 0;
        ObjectState dropped{-1, 100, "fixture-item", ObjectKind::GroundItem, true, 3};
        ObjectBatch batch{1, cell, {taken, dropped}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects) return false;
        if (!staticGroundCountAllowed(placed, taken) || staticGroundCountAllowed(taken, placed)
            || staticGroundCountAllowed(placed, dropped) || groundReplicaGone(batch, 100, dropped.baseId)) return false;
        batch.objects.pop_back();
        if (!groundReplicaGone(batch, 100, dropped.baseId)) return false;
        batch.complete = false;
        if (groundReplicaGone(batch, 100, dropped.baseId)) return false;
        auto invalid = dropped; invalid.count = 0;
        if (validObjectState(cell, invalid)) return false;
        invalid = dropped; invalid.kind = ObjectKind::Door;
        if (validObjectState(cell, invalid)) return false;
        return validObjectState(PlayerCell::exterior("sys::default", 0, 0), dropped)
            && !validObjectState(PlayerCell::exterior("sys::default", 1, 0), dropped);
    }

    bool activationSnapshotTest()
    {
        using namespace mwmp;
        const auto cell = PlayerCell::interior("test");
        ObjectState activator{0, 101, "fixture-switch", ObjectKind::Activator};
        activator.activationRevision = 7;
        ObjectBatch batch{1, cell, {activator}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects) return false;
        ActivationObservations tracker;
        if (tracker.observe(1, cell, activator) != 0) return false;
        activator.activationRevision = 9;
        if (tracker.observe(1, cell, activator) != 2 || tracker.observe(1, cell, activator) != 0) return false;
        activator.activationRevision = 8;
        if (tracker.observe(1, cell, activator) != 0 || tracker.observe(2, cell, activator) != 0) return false;
        tracker.prune([](auto, const auto&) { return false; });
        if (tracker.observe(1, cell, activator) != 0) return false;
        activator.kind = ObjectKind::Door;
        return !validObjectState(cell, activator);
    }

    bool objectTransformTest()
    {
        using namespace mwmp;
        const auto cell = PlayerCell::interior("test");
        ObjectState target{0, 123, "fixture-activator", ObjectKind::Activator};
        target.position = {100.f, 20.f, 10.f};
        target.rotation = {0.f, 0.f, -3.1f};
        ObjectTransform current{{0.f, 20.f, 10.f}, {0.f, 0.f, 3.1f}};
        const auto next = correctObjectTransform(cell, current, target, 0.1f);
        if (!next || next->position[0] <= 0.f || next->position[0] >= 100.f
            || next->rotation[2] <= 3.1f || std::abs(npcAngleDelta(next->rotation[2], target.rotation[2])) >= 0.0832f)
            return false;
        const auto same = correctObjectTransform(cell, {target.position, target.rotation}, target, 0.25f);
        if (!same || same->position != target.position || same->rotation != target.rotation) return false;
        target.position[0] = 1000.f;
        const auto snap = correctObjectTransform(cell, current, target, 0.1f);
        if (!snap || snap->position != target.position) return false;
        target.kind = ObjectKind::Door;
        if (correctObjectTransform(cell, current, target, 0.1f)) return false;
        target.kind = ObjectKind::Activator;
        target.enabled = false;
        if (correctObjectTransform(cell, current, target, 0.1f)) return false;
        target.enabled = true;
        target.position = {-1.f, -1.f, 0.f};
        current.position = {-8000.f, -8000.f, 0.f};
        const auto exterior = PlayerCell::exterior("sys::default", -1, -1);
        if (!correctObjectTransform(exterior, current, target, 0.1f)) return false;
        target.position[0] = 1.f;
        if (correctObjectTransform(exterior, current, target, 0.1f)) return false;
        target.position = {1.f, 2.f, 3.f};
        target.rotation[0] = std::numeric_limits<float>::quiet_NaN();
        if (correctObjectTransform(cell, current, target, 0.1f)) return false;
        target.rotation[0] = 0.f;
        return !correctObjectTransform(cell, current, target, 0.f)
            && !correctObjectTransform(cell, current, target, std::numeric_limits<float>::infinity());
    }

    bool objectLifecycleTest()
    {
        using namespace mwmp;
        const auto exterior = PlayerCell::exterior("sys::default", 0, 0);
        const auto neighbor = PlayerCell::exterior("sys::default", 1, 0);
        ObjectState value{-1, 222, "fixture-switch", ObjectKind::Activator};
        ObjectBatch batch{1, exterior, {value}, true};
        RakNet::BitStream packet;
        if (!writeObjectBatch(packet, RakNet::RakNetGUID{}, batch)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; ObjectBatch decoded;
        if (!packet.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !packet.Read(guid)
            || !readObjectBatch(packet, decoded) || decoded.objects != batch.objects) return false;
        GeneratedObjectClaims claims;
        claims.add(1, batch); claims.add(2, batch);
        if (claims.ambiguous(1, 222) || claims.ambiguous(2, 222)) return false;
        auto moved = value; moved.position[0] = 8192.f;
        claims.add(1, {2, neighbor, {moved}, true});
        if (!claims.ambiguous(1, 222) || claims.ambiguous(2, 222)) return false;
        if (generatedObjectGone(batch, 222, value.kind, value.baseId)) return false;
        batch.complete = false; batch.objects.clear();
        if (generatedObjectGone(batch, 222, value.kind, value.baseId)) return false;
        batch.complete = true;
        if (!generatedObjectGone(batch, 222, value.kind, value.baseId)) return false;
        auto invalid = value; invalid.activationRevision = 1;
        if (validObjectState(exterior, invalid)) return false;
        invalid = value; invalid.kind = ObjectKind::Container;
        if (validObjectState(exterior, invalid)) return false;
        invalid = value; invalid.count = 2;
        if (validObjectState(exterior, invalid)) return false;
        invalid = value; invalid.enabled = false;
        return !validObjectState(exterior, invalid);
    }

    bool objectAuthorityTest()
    {
        using namespace mwmp;
        const auto cell = PlayerCell::interior("authority");
        const auto now = std::chrono::steady_clock::now();
        if (!objectLocalGrantFresh(now, now + std::chrono::milliseconds(1999))
            || objectLocalGrantFresh(now, now + std::chrono::seconds(2))
            || objectLocalGrantFresh(now, now - std::chrono::milliseconds(1))
            || !objectReleaseApplies(5, 5) || objectReleaseApplies(6, 5)) return false;
        RakNet::BitStream packet;
        if (!writeObjectRelease(packet, RakNet::RakNetGUID{}, cell, 5)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; PlayerCell decoded; std::uint32_t sequence{};
        return packet.Read(type) && type == ID_MT_OBJECT_RELEASE && packet.Read(guid)
            && readObjectRelease(packet, decoded, sequence) && decoded == cell && sequence == 5;
    }

    bool objectStabilityTest()
    {
        using namespace mwmp;
        const auto cell = PlayerCell::interior("stability");
        ObjectState activator{0, 100, "fixture-switch", ObjectKind::Activator};
        ObjectBatch before{1, cell, {activator}, true};
        auto after = before; after.sequence = 2;
        const auto now = std::chrono::steady_clock::now();
        if (objectBatchDue(before, after, now, now + std::chrono::milliseconds(500))
            || !objectBatchDue(before, after, now, now + objectHeartbeat)) return false;
        after.objects[0].activationRevision = 1;
        if (!objectBatchDue(before, after, now, now)) return false;
        after = before; after.complete = false;
        if (!objectBatchDue(before, after, now, now)) return false;
        std::vector<ObjectState> captured;
        for (unsigned i = maxObjectStates; i > 0; --i)
        {
            auto item = activator; item.reference = i;
            if (!retainObjectCapture(captured, item)) return false;
        }
        ObjectState generated{-1, 200, "fixture-drop", ObjectKind::GroundItem};
        ObjectState tombstone{0, 201, "fixture-picked", ObjectKind::GroundItem, true, 0};
        if (retainObjectCapture(captured, generated) || retainObjectCapture(captured, tombstone)) return false;
        return captured.size() == maxObjectStates && captured[0] == generated
            && captured[1] == tombstone && captured.back().reference == maxObjectStates - 2;
    }

    mwmp::JournalValues journalFixture(bool first, unsigned stage)
    {
        mwmp::JournalValues values;
        const std::string quest = first ? "mt-quest-a" : "mt-quest-b";
        values.quests.emplace(quest, mwmp::QuestProgress{static_cast<std::int32_t>(stage * 10), stage == 2});
        if (stage) values.topics.emplace(first ? "mt-topic-a" : "mt-topic-b");
        values.complete = stage != 1;
        if (stage) values.history.push_back({quest, "info-10", 10});
        if (stage == 2)
        {
            values.history.push_back({quest, "info-20", 20});
            values.rewards.push_back({values.history.back(), {{"gold_001", first ? 100u : 75u}, {"mt-reward", 1u}}});
        }
        values.historyComplete = stage != 1;
        return values;
    }
    bool questRewardTest()
    {
        using namespace mwmp;
        JournalValues before, after;
        before.quests.emplace("quest", QuestProgress{10, false});
        before.history.push_back({"quest", "info-10", 10});
        after = before;
        after.quests.at("quest") = {20, true};
        after.history.push_back({"quest", "info-20", 20});
        const InventoryItems oldItems{{"gold_001", 20}, {"ingredient", 2}};
        const InventoryItems newItems{{"gold_001", 120}, {"ingredient", 1}, {"reward-item", 1}};
        const auto reward = observeQuestReward(before, after, oldItems, newItems);
        if (!reward || reward->stage != after.history.back()
            || reward->gains != InventoryItems{{"gold_001", 100}, {"reward-item", 1}}) return false;
        if (observeQuestReward(before, before, oldItems, newItems) || observeQuestReward(before, after, oldItems, oldItems)) return false;
        auto ambiguous = after; ambiguous.history.insert(ambiguous.history.end() - 1, {"quest", "info-15", 15});
        if (observeQuestReward(before, ambiguous, oldItems, newItems)) return false;
        QuestRewardLedger ledger;
        if (!ledger.record(*reward) || ledger.record(*reward) || !ledger.complete || ledger.entries.size() != 1) return false;
        auto conflict = *reward; conflict.gains["gold_001"] = 101;
        if (ledger.record(conflict) || ledger.complete || ledger.entries.front() != *reward) return false;
        ledger.attach(after);
        if (!validJournal({1, after}) || after.rewardHistoryComplete || after.rewards.size() != 1) return false;
        auto invalid = after; invalid.rewards.push_back(*reward);
        if (validJournal({1, invalid})) return false;
        invalid = after; invalid.rewards.front().gains["gold_001"] = 0;
        if (validJournal({1, invalid})) return false;
        invalid = after; invalid.rewards.front().gains["UPPER"] = 1;
        if (validJournal({1, invalid})) return false;
        for (unsigned i = 1; i < maxRewardObservations; ++i)
        {
            auto extra = *reward; extra.stage.info = "extra-" + std::to_string(i);
            if (!ledger.record(extra)) return false;
        }
        auto overflow = *reward; overflow.stage.info = "overflow";
        return !ledger.record(overflow) && ledger.entries.size() == maxRewardObservations;
    }

    bool questAuthorityTest()
    {
        using namespace mwmp;
        QuestAuthorityRegistry registry;
        PlayerJournal a{1, {}}, b{1, {}};
        const std::string id = "quest";
        a.values.quests.emplace(id, QuestProgress{10, false});
        a.values.history.push_back({id, "info-10", 10});
        b.values = a.values;
        std::map<RemotePlayerId, const PlayerJournal*> reports{{1, &a}};
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).owner != 1) return false;
        reports.emplace(2, &b);
        if (registry.refresh(reports)) return false;
        ++a.revision; a.values.quests.at(id) = {20, true};
        a.values.history.push_back({id, "info-20", 20});
        a.values.rewards.push_back({a.values.history.back(), {{"gold_001", 100}}});
        if (!registry.refresh(reports)) return false;
        const auto active = registry.snapshot.entries.at(id);
        if (!authorityMatches(active, 1, a, a.values.history.back(), true) || !active.rewardObserved
            || authorityMatches(active, 2, a, a.values.history.back(), true)) return false;
        auto stale = a; ++stale.revision;
        if (authorityMatches(active, 1, stale, a.values.history.back(), true)) return false;
        RakNet::BitStream packet;
        if (!writeQuestAuthority(packet, RakNet::RakNetGUID{}, registry.snapshot)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; QuestAuthoritySnapshot decoded;
        if (!packet.Read(type) || type != ID_MT_QUEST_AUTHORITY || !packet.Read(guid)
            || !readQuestAuthority(packet, decoded) || decoded.revision != registry.snapshot.revision
            || decoded.entries != registry.snapshot.entries) return false;
        ++b.revision; b.values.quests.at(id) = {20, true}; b.values.history.push_back({id, "different-info", 20});
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Conflict
            || authorityMatches(registry.snapshot.entries.at(id), 1, a, a.values.history.back(), true)) return false;
        reports.erase(1);
        if (registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Conflict) return false;
        ++b.revision; b.values = a.values;
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).owner != 2
            || !authorityMatches(registry.snapshot.entries.at(id), 2, b, b.values.history.back(), true)) return false;
        auto invalid = registry.snapshot;
        invalid.entries.at(id).journalRevision = 0;
        if (validQuestAuthority(invalid)) return false;
        b.values.historyComplete = false; ++b.revision;
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Frozen) return false;
        b.values = a.values; ++b.revision;
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Active) return false;
        b.values.history.pop_back(); b.values.quests.at(id) = {10, false}; ++b.revision;
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Conflict
            || registry.snapshot.entries.at(id).stage.index != 20) return false;
        reports.clear();
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Frozen) return false;
        if (registry.snapshot.entries.at(id).rewardObserved || !validQuestAuthority(registry.snapshot)) return false;

        // Three reporters: a short common path must not conceal divergent branches.
        QuestAuthorityRegistry initial;
        PlayerJournal prefix{1, {}}, left{1, {}}, right{1, {}};
        prefix.values.quests.emplace(id, QuestProgress{10, false});
        prefix.values.history.push_back({id, "info-10", 10});
        left.values = prefix.values;
        left.values.quests.at(id) = {20, false};
        left.values.history.push_back({id, "left-20", 20});
        right.values = left.values;
        right.values.history.back().info = "right-20";
        reports = {{1, &prefix}, {2, &left}, {3, &right}};
        if (!initial.refresh(reports) || !initial.tracks.empty()
            || initial.snapshot.entries.at(id).status != QuestAuthorityStatus::Conflict
            || !validQuestAuthority(initial.snapshot)) return false;
        right.values = left.values; ++right.revision;
        if (!initial.refresh(reports) || initial.snapshot.entries.at(id).owner != 2
            || initial.snapshot.entries.at(id).stage.index != 20) return false;
        left.values.rewards.push_back({left.values.history.back(), {{"gold_001", 100}}});
        ++left.revision;
        right.values.rewards.push_back({right.values.history.back(), {{"gold_001", 200}}});
        ++right.revision;
        return initial.refresh(reports) && !initial.snapshot.entries.at(id).rewardObserved
            && !initial.tracks.at(id).evidenceConsistent && validQuestAuthority(initial.snapshot);
    }

    mwmp::SharedGlobals globalFixture(unsigned stage)
    {
        return {{"mt_shared_short", {'s', static_cast<double>(stage + 1)}},
            {"mt_shared_long", {'l', 1000000000.0 + stage}},
            {"mt_shared_float", {'f', 0.25 + 0.5 * stage}}};
    }

    bool cellProgressTest()
    {
        using namespace mwmp;
        CellProgressRegistry registry;
        const auto cell = PlayerCell::interior("mt-progress");
        const auto neighbor = PlayerCell::exterior("sys::default", 1, 2);
        if (registry.visit({}) || !registry.visit(cell) || !registry.visit(cell)
            || registry.cells.at(cell).visits != 2 || registry.cells.at(cell).revision != 2) return false;
        ObjectState door{0, 77, "fixture-door", ObjectKind::Door};
        ObjectState item{0, 88, "fixture-item", ObjectKind::GroundItem};
        ObjectState activation{0, 99, "fixture-switch", ObjectKind::Activator};
        activation.activationRevision = 3;
        ObjectState generated{-1, 100, "fixture-drop", ObjectKind::GroundItem};
        ObjectBatch full{1, cell, {door, item, activation, generated}, true};
        if (!registry.observe(full) || registry.observe(full)) return false;
        auto jitter = full;
        jitter.objects.front().position[0] += 0.1f;
        const auto beforeJitter = registry.cells.at(cell).revision;
        if (registry.observe(jitter) || registry.cells.at(cell).revision != beforeJitter) return false;
        const auto& initial = registry.cells.at(cell);
        if (!initial.archive || initial.archive->objects.size() != 3 || !initial.archive->complete
            || initial.archive->objects.back().activationRevision) return false;
        item.count = 0;
        ObjectBatch partial{2, cell, {item}, false};
        if (!registry.observe(partial) || registry.observe(partial)
            || registry.observe({3, cell, {}, false})) return false;
        const auto& retained = registry.cells.at(cell);
        if (retained.archive->complete || retained.archive->objects.size() != 3
            || retained.archive->objects[1].count != 0 || retained.visits != 2) return false;
        auto invalid = item; invalid.baseId = "different-item";
        if (registry.observe({4, cell, {invalid}, false}) || registry.observe({4, cell, {invalid}, true})) return false;
        if (!registry.visit(neighbor) || registry.cells.at(cell).archive->objects.size() != 3) return false;
        RakNet::BitStream packet;
        const RakNet::RakNetGUID server{};
        unsigned char type{}; RakNet::RakNetGUID guid; CellProgress decoded;
        if (!writeCellProgress(packet, server, retained) || !packet.Read(type) || type != ID_MT_CELL_PROGRESS
            || !packet.Read(guid) || !readCellProgress(packet, guid, decoded)
            || decoded.cell != cell || decoded.revision != retained.revision || decoded.visits != 2
            || !decoded.archive || decoded.archive->objects != retained.archive->objects) return false;
        RakNet::BitStream trailing;
        if (!writeCellProgress(trailing, server, retained)) return false;
        trailing.Write(static_cast<unsigned char>(0));
        if (!trailing.Read(type) || !trailing.Read(guid) || readCellProgress(trailing, guid, decoded)) return false;
        if (!registry.observe({5, cell, {door}, true}) || registry.cells.at(cell).archive->objects.size() != 2
            || registry.cells.at(cell).archive->complete) return false;
        const auto& archived = registry.cells.at(cell);
        auto restored = item; restored.count = 1;
        if (liveCellAcquisitionCompatible(archived, {6, cell, {door, restored}, true})
            || !liveCellAcquisitionCompatible(archived, {6, cell, {door, item}, true})) return false;
        ObjectState chest{0, 123, "fixture-chest", ObjectKind::Container};
        chest.container.present = true;
        chest.container.items.emplace("fixture-item", 2);
        if (!registry.observe({7, cell, {chest}, false})) return false;
        auto unknown = chest; unknown.container = {};
        if (liveCellAcquisitionCompatible(registry.cells.at(cell), {8, cell, {unknown, item}, true})
            || !liveCellAcquisitionCompatible(registry.cells.at(cell), {8, cell, {chest, item}, true})) return false;
        CellProgressRegistry bounded;
        for (unsigned i = 0; i < maxProgressCells; ++i)
            if (!bounded.visit(PlayerCell::interior("cell-" + std::to_string(i)))) return false;
        return !bounded.visit(PlayerCell::interior("overflow")) && bounded.cells.size() == maxProgressCells;
    }

    bool globalSyncTest()
    {
        using namespace mwmp;
        using Clock = std::chrono::steady_clock;
        const auto now = Clock::time_point{} + std::chrono::seconds(60);
        GlobalRegistry registry;
        GlobalProposal first{1, 0, globalFixture(0)};
        if (registry.accept(2, 1, first, now) || !registry.accept(1, 1, first, now)
            || registry.checkpoint.revision != 1) return false;
        GlobalProposal next{2, 1, globalFixture(1)};
        if (registry.accept(1, 1, next, now + std::chrono::milliseconds(100))
            || !registry.accept(1, 1, next, now + std::chrono::seconds(1))) return false;
        if (registry.accept(1, 1, next, now + std::chrono::seconds(2))) return false;
        GlobalProposal bad{3, 2, next.values};
        bad.values.at("mt_shared_short").value = 32768.0;
        if (validGlobalProposal(bad)) return false;
        bad.values = next.values; bad.values.at("mt_shared_long").type = 'f';
        if (validGlobalProposal(bad)) return false;
        bad.values = next.values; bad.values.at("mt_shared_float").value = std::numeric_limits<double>::quiet_NaN();
        if (validGlobalProposal(bad)) return false;
        bad.values = next.values; bad.values.emplace("gamehour", SharedGlobalValue{'f', 8.0});
        if (validGlobalProposal(bad)) return false;
        bad.values = next.values; bad.values.erase("mt_shared_long");
        if (registry.accept(1, 1, bad, now + std::chrono::seconds(2))) return false;
        if (!registry.reconcileOwner(2) || registry.checkpoint.owner || registry.checkpoint.values != next.values) return false;
        GlobalProposal takeover{1, 3, globalFixture(2)};
        if (registry.accept(2, 2, takeover, now + std::chrono::seconds(3))) return false;
        takeover.values = next.values;
        if (!registry.accept(2, 2, takeover, now + std::chrono::seconds(3))
            || registry.checkpoint.owner != 2 || registry.checkpoint.revision != 4) return false;
        RakNet::BitStream out;
        if (!writeGlobals(out, RakNet::RakNetGUID{}, takeover)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; GlobalProposal decoded;
        if (!out.Read(type) || type != ID_MT_GLOBAL_PROPOSAL || !out.Read(guid)
            || !readGlobals(out, decoded) || decoded.sequence != takeover.sequence
            || decoded.baseRevision != takeover.baseRevision || decoded.values != takeover.values) return false;
        RakNet::BitStream reply;
        GlobalCheckpoint state;
        return writeGlobals(reply, RakNet::RakNetGUID{}, registry.checkpoint)
            && reply.Read(type) && type == ID_MT_GLOBAL_STATE && reply.Read(guid)
            && readGlobals(reply, state) && state == registry.checkpoint;
    }

    bool regionalWeatherTest()
    {
        using namespace mwmp;
        using Clock = std::chrono::steady_clock;
        const auto now = Clock::time_point{} + std::chrono::seconds(60);
        RegionalWeatherRegistry registry;
        unsigned changes = 0;
        auto notify = [&](const RegionWeatherState&) { ++changes; };
        const auto a = PlayerCell::exterior("sys::default", 1, 2);
        const auto b = PlayerCell::exterior("sys::default", 3, 4);
        RegionWeatherProposal first{1, a, "bitter coast region", 4};
        RegionWeatherProposal second{1, b, "ashlands region", 6};
        if (!registry.accept(1, first, a, now, notify) || !registry.accept(2, second, b, now, notify)
            || changes != 2 || registry.states.size() != 2) return false;
        if (registry.accept(2, first, a, now + std::chrono::seconds(1), notify)
            || registry.accept(1, first, b, now + std::chrono::seconds(1), notify)
            || registry.accept(1, first, a, now + std::chrono::seconds(1), notify)) return false;
        ++first.sequence;
        if (!registry.accept(1, first, a, now + std::chrono::seconds(2), notify) || changes != 2) return false;
        ++first.sequence; first.target = 5;
        if (!registry.accept(1, first, a, now + std::chrono::seconds(3), notify) || changes != 3) return false;
        registry.releaseOwner(1, PlayerCell::interior("inn"), notify);
        if (registry.states.at(first.region).owner || registry.states.at(first.region).target != 5 || changes != 4) return false;
        auto wrong = first; wrong.target = 0;
        if (registry.accept(3, wrong, a, now + std::chrono::seconds(4), notify)
            || !registry.accept(3, first, a, now + std::chrono::seconds(4), notify)) return false;
        registry.expire(now + std::chrono::seconds(8), notify);
        if (registry.states.at(second.region).owner || registry.states.at(first.region).owner != 3 || changes != 6) return false;
        auto invalid = first; invalid.target = 10;
        if (validRegionWeather(invalid)) return false;
        RakNet::BitStream out;
        if (!writeRegionWeather(out, RakNet::RakNetGUID{}, first)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; RegionWeatherProposal decoded;
        if (!out.Read(type) || type != ID_MT_REGION_WEATHER_PROPOSAL || !out.Read(guid)
            || !readRegionWeather(out, decoded) || decoded.region != first.region || decoded.cell != a
            || decoded.target != first.target || decoded.sequence != first.sequence) return false;
        RakNet::BitStream reply;
        RegionWeatherState state;
        return writeRegionWeather(reply, RakNet::RakNetGUID{}, registry.states.at(first.region))
            && reply.Read(type) && type == ID_MT_REGION_WEATHER_STATE && reply.Read(guid)
            && readRegionWeather(reply, state) && state == registry.states.at(first.region);
    }

    bool worldTimeTest()
    {
        using namespace mwmp;
        const SharedWorld shared{1, 7, {13, 0.5f, 30.f, 1, 2, 0.25f}};
        const double target = worldHours(shared.values);
        const auto follow = planWorldTime(target - 0.005, 60.f, shared, false, 0.1);
        if (follow.mode != WorldTimeMode::Follow || follow.advanceHours <= 0 || follow.advanceHours >= 0.005) return false;
        const auto behind = planWorldTime(target - 1.0, 60.f, shared, false, 0.1);
        if (behind.mode != WorldTimeMode::CatchUp || behind.advanceHours <= follow.advanceHours
            || behind.advanceHours > 0.03) return false;
        const auto ahead = planWorldTime(target + 1.0, 30.f, shared, false, 0.1);
        if (ahead.mode != WorldTimeMode::Hold || ahead.advanceHours != 0.0) return false;
        const auto owner = planWorldTime(target, 30.f, shared, true, 0.1);
        if (owner.mode != WorldTimeMode::Local || std::abs(owner.advanceHours - 30.0 / 36000.0) > 1e-9) return false;
        const auto slowFrame = planWorldTime(target, 30.f, shared, true, 0.5);
        if (std::abs(slowFrame.advanceHours - 0.5 * 30.0 / 3600.0) > 1e-9) return false;
        auto frozen = shared; frozen.owner = 0;
        if (planWorldTime(target + 1.0, 30.f, frozen, false, 0.1).mode != WorldTimeMode::Local
            || planWorldTime(target - 1.0, 30.f, frozen, false, 0.1).mode != WorldTimeMode::CatchUp) return false;
        if (planWorldTime(target - 49.0, 30.f, shared, false, 0.1).mode != WorldTimeMode::Incompatible
            || planWorldTime(target, 30.f, shared, false, -1.0).advanceHours != 0.0) return false;
        auto stopped = shared; stopped.values.timeScale = 0.f;
        if (planWorldTime(target - 0.005, 30.f, stopped, false, 0.1).advanceHours <= 0
            || planWorldTime(target, 30.f, stopped, false, 0.1).advanceHours != 0.0) return false;
        // Approach a server-confirmed time across midnight without overshooting.
        double local = 12.0 * 24.0 + 23.75;
        for (unsigned i = 0; i < 1000; ++i)
        {
            const auto plan = planWorldTime(local, 30.f, shared, false, 0.1);
            if (plan.advanceHours < 0 || local + plan.advanceHours > target + 1e-9) return false;
            local += plan.advanceHours;
        }
        return target - local < worldClockTolerance;
    }

    bool worldFoundationTest()
    {
        using namespace mwmp;
        using Clock = std::chrono::steady_clock;
        const auto now = Clock::time_point{} + std::chrono::seconds(60);
        WorldRegistry registry;
        WorldProposal first{1, {12, 8.f, 30.f, 1, 2, 0.25f}};
        if (!registry.accept(1, first, now) || registry.checkpoint.revision != 1) return false;
        if (registry.accept(2, first, now + std::chrono::seconds(1))
            || registry.accept(1, first, now + std::chrono::seconds(1))) return false;
        auto next = first; next.sequence = 2; next.values.hour = 18.f;
        if (!registry.accept(1, next, now + std::chrono::seconds(1))) return false;
        auto heartbeat = next; ++heartbeat.sequence;
        const auto revision = registry.checkpoint.revision;
        if (!registry.accept(1, heartbeat, now + std::chrono::seconds(3))
            || registry.checkpoint.revision != revision) return false;
        if (registry.expire(now + std::chrono::seconds(10))
            || !registry.expire(now + std::chrono::seconds(11)) || registry.checkpoint.owner
            || registry.checkpoint.values != next.values) return false;
        if (registry.accept(2, first, now + std::chrono::seconds(12))
            || !registry.accept(2, next, now + std::chrono::seconds(12))) return false;
        auto invalid = next; invalid.values.hour = 24.f;
        if (validWorldProposal(invalid)) return false;
        RakNet::BitStream out;
        if (!writeWorldProposal(out, RakNet::RakNetGUID{}, next)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; WorldProposal decoded;
        if (!out.Read(type) || type != ID_MT_WORLD_PROPOSAL || !out.Read(guid)
            || !readWorldProposal(out, decoded) || decoded.sequence != next.sequence || decoded.values != next.values) return false;
        RakNet::BitStream state;
        SharedWorld shared;
        if (!writeSharedWorld(state, RakNet::RakNetGUID{}, registry.checkpoint)
            || !state.Read(type) || type != ID_MT_WORLD_STATE || !state.Read(guid)
            || !readSharedWorld(state, shared) || shared != registry.checkpoint) return false;
        return registry.release(2) && !registry.checkpoint.owner && registry.checkpoint.values == next.values;
    }

    bool questStabilityTest()
    {
        using namespace mwmp;
        using Clock = std::chrono::steady_clock;
        const auto now = Clock::time_point{} + std::chrono::seconds(60);
        if (journalFresh({}, now) || journalFresh(now + std::chrono::seconds(1), now)
            || !journalFresh(now, now) || journalFresh(now, now + journalTimeout)) return false;
        if (dialogueFresh({}, Clock::time_point{} + std::chrono::seconds(1))) return false;
        PlayerJournal a{7, {}}, b = a;
        if (!journalRevisionAcceptable(a, b)) return false;
        b.values.topics.emplace("topic");
        if (journalRevisionAcceptable(a, b)) return false;
        b.revision = 8;
        if (!journalRevisionAcceptable(a, b)) return false;
        b.revision = 6;
        if (journalRevisionAcceptable(a, b)) return false;
        const std::string id = "quest";
        a.values.quests.emplace(id, QuestProgress{10, false});
        a.values.history.push_back({id, "info-10", 10});
        QuestAuthorityRegistry registry;
        std::map<RemotePlayerId, const PlayerJournal*> reports{{1, &a}};
        if (!registry.refresh(reports)) return false;
        const auto revision = registry.snapshot.revision;
        if (registry.refresh(reports) || registry.snapshot.revision != revision) return false;
        reports[1] = nullptr; reports[2] = &a;
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Frozen
            || registry.snapshot.entries.at(id).owner != 1) return false;
        reports[1] = &a;
        if (!registry.refresh(reports) || registry.snapshot.entries.at(id).status != QuestAuthorityStatus::Active) return false;
        QuestRewardLedger ledger;
        if (!ledger.record({a.values.history.back(), {{"gold_001", 10}}})) return false;
        ledger.attach(a.values);
        if (a.values.rewards.size() != 1 || !a.values.rewardHistoryComplete) return false;
        a.values.history.clear(); ledger.attach(a.values);
        return a.values.rewards.empty() && !a.values.rewardHistoryComplete && ledger.entries.size() == 1;
    }

    bool journalCodecTest()
    {
        using namespace mwmp;
        PlayerJournal value{1, journalFixture(true, 2)};
        RakNet::BitStream packet;
        if (!writeJournal(packet, RakNet::RakNetGUID{}, value)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; PlayerJournal decoded;
        if (!packet.Read(type) || type != ID_MT_PLAYER_JOURNAL || !packet.Read(guid)
            || !readJournal(packet, decoded) || decoded.revision != value.revision || decoded.values != value.values) return false;
        value.values.topics.insert("UPPER"); if (validJournal(value)) return false;
        value = {1, {}};
        for (unsigned i = 0; i <= maxJournalQuests; ++i)
            value.values.quests.emplace("quest-" + std::to_string(i), QuestProgress{});
        return !validJournal(value);
    }

    bool journalBindingTest()
    {
        using namespace mwmp;
        const auto local = journalFixture(true, 1);
        const auto remote = journalFixture(true, 2);
        const auto lookup = [](std::string_view quest, std::string_view info) -> std::optional<std::int32_t> {
            if (quest == "mt-quest-a" && info == "info-10") return 10;
            if (quest == "mt-quest-a" && info == "info-20") return 20;
            return std::nullopt;
        };
        if (bindJournalRecord(remote.history[0], lookup) != JournalMatch::Known
            || bindJournalRecord({"mt-quest-a", "info-10", 11}, lookup) != JournalMatch::StageMismatch
            || bindJournalRecord({"unknown", "info-10", 10}, lookup) != JournalMatch::Missing
            || compareJournalRecord(local, remote.history[0]) != JournalDifference::Shared
            || compareJournalRecord(local, remote.history[1]) != JournalDifference::Unknown) return false;
        auto complete = local; complete.historyComplete = true;
        if (compareJournalRecord(complete, remote.history[1]) != JournalDifference::RemoteOnly) return false;
        PlayerJournal invalid{1, remote}; invalid.values.history.push_back(remote.history[0]);
        if (validJournal(invalid)) return false;
        invalid = {1, remote}; invalid.values.history[0].index = -1;
        if (validJournal(invalid)) return false;
        invalid = {1, {}};
        for (unsigned i = 0; i <= maxJournalHistory; ++i)
            invalid.values.history.push_back({"mt-quest-a", "info-" + std::to_string(i), 10});
        return !validJournal(invalid);
    }

    bool questStageTest()
    {
        using namespace mwmp;
        const std::string id = "mt-quest-a";
        JournalValues local, remote;
        local.quests.emplace(id, QuestProgress{10, false});
        local.history.push_back({id, "info-10", 10});
        remote = local;
        remote.quests.at(id).index = 20;
        const JournalRecord next{id, "info-20", 20};
        remote.history.push_back(next);
        if (planQuestStage(local, remote, id, next) != next) return false;
        auto invalid = remote; invalid.quests.at(id).finished = true;
        if (planQuestStage(local, invalid, id, next)) return false;
        invalid = remote; invalid.historyComplete = false;
        if (planQuestStage(local, invalid, id, next)) return false;
        invalid = remote; invalid.history.front().info = "different-path";
        if (planQuestStage(local, invalid, id, next)) return false;
        invalid = remote; invalid.history.insert(invalid.history.begin() + 1, {id, "info-15", 15});
        if (planQuestStage(local, invalid, id, next)) return false;
        invalid = local; invalid.quests.at(id).index = 20; invalid.history.push_back(next);
        if (planQuestStage(invalid, remote, id, next) || planQuestStage(remote, local, id, local.history[0])) return false;
        invalid = local; invalid.quests.clear();
        return !planQuestStage(invalid, remote, id, next);
    }

    bool questCompletionTest()
    {
        using namespace mwmp;
        const std::string id = "mt-completion-fixture";
        JournalValues local, remote;
        local.quests.emplace(id, QuestProgress{20, false});
        local.history = {{id, "start", 10}, {id, "middle", 20}};
        remote = local;
        const JournalRecord final{id, "final", 30};
        remote.quests.at(id) = {30, true};
        remote.history.push_back(final);
        const auto plan = [&](const JournalValues& a, const JournalValues& b) {
            return planQuestStage(a, b, id, final, QuestTransition::Complete);
        };
        if (plan(local, remote) != final || planQuestStage(local, remote, id, final)) return false;
        auto invalid = remote; invalid.quests.at(id).finished = false;
        if (plan(local, invalid)) return false;
        invalid = remote; invalid.history.pop_back();
        if (plan(local, invalid)) return false;
        invalid = remote; invalid.history.front().info = "alternate-start";
        if (plan(local, invalid)) return false;
        invalid = remote; invalid.historyComplete = false;
        if (plan(local, invalid)) return false;
        invalid = remote; invalid.quests.at(id).index = 40;
        if (plan(local, invalid)) return false;
        invalid = local; invalid.quests.at(id).finished = true;
        if (plan(invalid, remote) || plan(remote, remote)) return false;
        invalid = local; invalid.historyComplete = false;
        return !plan(invalid, remote);
    }

    bool dialogueSessionTest()
    {
        using namespace mwmp;
        DialogueSession value{1, {true, PlayerCell::interior("mt-probe-cell"), 0, 42, "fixture-npc", "little advice", {true, true, {0, 7, -2}, 1, -3}}};
        RakNet::BitStream packet;
        if (!writeDialogueSession(packet, RakNet::RakNetGUID{}, value)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; DialogueSession decoded;
        if (!packet.Read(type) || type != ID_MT_DIALOGUE_SESSION || !packet.Read(guid)
            || !readDialogueSession(packet, decoded) || decoded.revision != 1 || decoded.values != value.values) return false;
        // Reject malformed wire flags as well as invalid decoded state.
        RakNet::BitStream malformed;
        malformed.Write(value.revision); malformed.Write(static_cast<std::uint8_t>(1));
        writeCell(malformed, value.values.cell);
        malformed.Write(value.values.contentFile); malformed.Write(value.values.reference);
        writeAppearanceId(malformed, value.values.baseId); writeAppearanceId(malformed, value.values.topicId);
        malformed.Write(static_cast<std::uint8_t>(4));
        malformed.Write(static_cast<std::uint32_t>(0)); malformed.Write(static_cast<std::int32_t>(0));
        malformed.Write(static_cast<std::uint8_t>(0));
        if (readDialogueSession(malformed, decoded)) return false;
        auto badChoice = value;
        badChoice.values.choices.offered = {1, 1};
        if (validDialogueSession(badChoice)) return false;
        badChoice = value; badChoice.values.choices.offered.resize(maxDialogueChoices + 1);
        if (validDialogueSession(badChoice)) return false;
        badChoice = value; badChoice.values.choices.awaiting = false;
        if (validDialogueSession(badChoice)) return false;
        badChoice = value; badChoice.values.choices.selection = 0;
        if (validDialogueSession(badChoice)) return false;
        badChoice = value; badChoice.values.choices.complete = false;
        if (validDialogueSession(badChoice)) return false;
        badChoice = {2, {}}; badChoice.values.choices.selection = 1;
        if (validDialogueSession(badChoice)) return false;
        auto invalid = value; invalid.values.topicId = "Invalid Topic";
        if (validDialogueSession(invalid)) return false;
        invalid = value; invalid.values.topicId = std::string(129, 'a');
        if (validDialogueSession(invalid)) return false;
        invalid = {2, {}}; invalid.values.topicId = "rumors";
        if (validDialogueSession(invalid)) return false;
        invalid = value; invalid.values.contentFile = -1;
        if (validDialogueSession(invalid)) return false;
        invalid = value; invalid.values.active = false;
        if (validDialogueSession(invalid)) return false;
        invalid = value; invalid.values.cell = {};
        if (validDialogueSession(invalid)) return false;
        RakNet::BitStream close;
        if (!writeDialogueSession(close, RakNet::RakNetGUID{}, {2, {}})
            || !close.Read(type) || !close.Read(guid) || !readDialogueSession(close, decoded)
            || decoded.revision != 2 || decoded.values != DialogueValues{}) return false;
        const auto now = std::chrono::steady_clock::now();
        DialogueRequests requests;
        requests.remember(value, now);
        auto heartbeat = value; ++heartbeat.revision;
        requests.remember(heartbeat, now + dialogueHeartbeat);
        auto wrong = value; wrong.values.reference = 43;
        if (requests.acknowledge(wrong, 0, now + dialogueHeartbeat)) return false;
        if (requests.acknowledge(value, 0, now + dialogueHeartbeat) != now) return false;
        if (requests.acknowledge(value, 1, now + dialogueHeartbeat)) return false;
        if (requests.acknowledge(heartbeat, 1, now + dialogueHeartbeat) != now + dialogueHeartbeat) return false;
        auto third = heartbeat; ++third.revision;
        requests.remember(third, now + dialogueHeartbeat);
        if (requests.acknowledge({third.revision, {}}, 2, now + dialogueHeartbeat) != now + dialogueHeartbeat) return false;
        requests.remember(third, now);
        if (requests.acknowledge(third, 2, now + dialogueTimeout)) return false;
        return dialogueFresh(now, now) && !dialogueFresh(now, now + dialogueTimeout);
    }

    bool worldRecoveryTest()
    {
        using namespace mwmp;
        const WorldReplay fence{true, 8, 3, 2, 4, 7};
        if (!worldReplayMatches(fence, 8, 3, 2, 4, 7) || worldReplayMatches(fence, 8, 3, 1, 4, 7)
            || worldReplayMatches(fence, 8, 3, 2, 4, 6)) return false;
        auto invalidFence = fence; invalidFence.questRevision = 0;
        if (validWorldReplay(invalidFence)) return false;
        RakNet::BitStream wire;
        if (!writeWorldReplay(wire, RakNet::RakNetGUID{}, fence)) return false;
        unsigned char type{}; RakNet::RakNetGUID guid; WorldReplay decoded;
        if (!wire.Read(type) || type != ID_MT_WORLD_REPLAY || !wire.Read(guid) || !readWorldReplay(wire, decoded)
            || !decoded.recovered || !worldReplayMatches(decoded, 8, 3, 2, 4, 7)) return false;
        RakNet::BitStream ack;
        if (!writeWorldReplay(ack, RakNet::RakNetGUID{}, fence, true)
            || !ack.Read(type) || type != ID_MT_WORLD_REPLAY_ACK || !ack.Read(guid)
            || !readWorldReplay(ack, decoded) || decoded != fence) return false;
        const auto now = std::chrono::steady_clock::time_point{} + std::chrono::seconds(60);
        const auto presence = PlayerCell::interior("authority-fixture");
        if (!authorityPresenceFresh(presence, now, now)
            || authorityPresenceFresh({}, now, now)
            || authorityPresenceFresh(presence, {}, now)
            || authorityPresenceFresh(presence, now + std::chrono::seconds(1), now)
            || authorityPresenceFresh(presence, now, now + authorityPresenceTimeout)) return false;
        SharedWorld world{8, 0, {13, 6.f, 30.f, 1, 2, 0.25f}};
        auto time = world.values;
        if (!recoveredClockCompatible(world, time)) return false;
        time.hour = 5.f;
        if (recoveredClockCompatible(world, time)) return false;
        time = world.values; time.daysPassed += 3;
        if (recoveredClockCompatible(world, time)) return false;
        const auto cell = PlayerCell::interior("recovery");
        ObjectState item{0, 99, "fixture-item", ObjectKind::GroundItem, true, 0};
        ObjectBatch batch{1, cell, {item}, true};
        CellProgress progress{2, cell, 1, batch};
        if (!recoveredCellCompatible(progress, batch)) return false;
        batch.objects.front().count = 1;
        if (recoveredCellCompatible(progress, batch)) return false;
        batch.objects.clear();
        if (recoveredCellCompatible(progress, batch)) return false;
        batch = *progress.archive; batch.complete = false;
        if (recoveredCellCompatible(progress, batch)) return false;
        return true;
    }

    int runWorldRecoveryProbe(unsigned short port)
    {
        using namespace mwmp;
        ClientSession session;
        const ClientManifest manifest{{"MT-test.esm", 3421780262u}};
        const auto cell = PlayerCell::interior("MT-probe-cell");
        if (session.connect(port, manifest, "RecoveryProbe") != 0
            || !session.publishSnapshot(cell, {1.f, 2.f, 3.f}, {0.f, 0.f, 0.f})) return 80;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
        while (!session.worldReplayReady() && std::chrono::steady_clock::now() < deadline)
        {
            if (!session.poll()) return 81;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const auto entry = session.cellProgress().find(cell);
        if (!session.worldWasRecovered() || !session.sharedWorld().revision || session.sharedWorld().owner
            || session.sharedWorld().values != WorldValues{13, 6.f, 30.f, 1, 2, 0.25f}
            || !session.sharedGlobals().revision || session.sharedGlobals().owner
            || session.sharedGlobals().values != globalFixture(2) || session.regionalWeather().size() != 2
            || entry == session.cellProgress().end() || !entry->second.archive || entry->second.visits < 4
            || !session.objectSnapshots().empty() || session.hasLocalObjectAuthority(cell)) return 82;
        for (const auto& [id, weather] : session.regionalWeather()) if (weather.owner) return 82;
        const auto& restoredQuests = session.questAuthority().entries;
        for (const auto* id : {"mt-quest-a", "mt-quest-b"})
        {
            const auto quest = restoredQuests.find(id);
            if (quest == restoredQuests.end() || quest->second.owner || quest->second.journalRevision
                || quest->second.status != QuestAuthorityStatus::Frozen || !quest->second.finished
                || quest->second.stage.index != 20 || quest->second.rewardObserved) return 82;
        }
        auto staleJournal = journalFixture(true, 1);
        staleJournal.historyComplete = true;
        if (!session.publishJournal(staleJournal)) return 84;
        const auto archive = *entry->second.archive;
        const auto tombstone = std::find_if(archive.objects.begin(), archive.objects.end(),
            [](const auto& object) { return object.reference == 99 && object.count == 0; });
        if (tombstone == archive.objects.end()) return 83;
        auto stale = archive.objects;
        stale[static_cast<std::size_t>(tombstone - archive.objects.begin())].count = 1;
        if (!session.publishObjects(cell, stale, true)) return 84;
        const auto blockedUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(800);
        while (std::chrono::steady_clock::now() < blockedUntil)
        {
            if (!session.poll() || session.hasLocalObjectAuthority(cell)) return 85;
            const auto& q = session.questAuthority().entries.at("mt-quest-a");
            if (q.owner || q.stage.index != 20 || q.status == QuestAuthorityStatus::Active) return 85;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!session.publishObjects(cell, archive.objects, true)) return 86;
        const auto clock = session.sharedWorld().values;
        if (!session.publishWorld(clock)) return 86;
        auto compatibleJournal = journalFixture(true, 2);
        compatibleJournal.rewards.clear();
        if (!session.publishJournal(compatibleJournal)) return 86;
        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (!session.poll()) return 87;
            const auto& q = session.questAuthority().entries.at("mt-quest-a");
            if (session.hasLocalObjectAuthority(cell) && session.isLocalPlayer(session.sharedWorld().owner)
                && q.status == QuestAuthorityStatus::Active && session.isLocalPlayer(q.owner)
                && q.finished && q.stage.index == 20 && !q.rewardObserved)
            {
                std::cout << "MT_QUEST_RESTART_RECOVERY_OK" << std::endl;
                std::cout << "MT_WORLD_RESTART_RECOVERY_OK" << std::endl;
                session.disconnect();
                return session.worldReplayReady() || !session.cellProgress().empty() ? 88 : 0;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return 89;
    }

    int runSnapshotProbe(unsigned short port, bool first)
    {
        static_assert(mwmp::multiplayerUiSelfTest());
        std::cout << "MT_MULTIPLAYER_UI_POLICY_OK" << std::endl;
        static_assert(mwmp::gameplayCompatibilitySelfTest());
        if (!gameplayItemCodecTest()) return 95;
        std::cout << "MT_GAMEPLAY_COMPATIBILITY_OK" << std::endl;
        if (!mwmp::runtimeSelectionSelfTest() || !mwmp::clientRuntimeWindowSelfTest()) return 94;
        std::cout << "MT_CLIENT_RUNTIME_POLICY_OK" << std::endl;
        if (!mwmp::interpolationSelfTest()) return 93;
        std::cout << "MT_INTERPOLATION_POLICY_OK" << std::endl;
        if (!mwmp::playerSnapshotTrafficTest()) return 90;
        std::cout << "MT_PLAYER_TRAFFIC_POLICY_OK" << std::endl;
        if (!playerCombatSnapshotCodecTest()) return 112;
        std::cout << "MT_PLAYER_COMBAT_SNAPSHOT_CODEC_OK" << std::endl;
        if (!dialogueSessionTest()) return 69;
        std::cout << "MT_DIALOGUE_CODEC_OK" << std::endl;
        if (!questCompletionTest()) return 68;
        std::cout << "MT_QUEST_COMPLETION_PLAN_OK" << std::endl;
        if (!questStageTest()) return 67;
        std::cout << "MT_QUEST_STAGE_PLAN_OK" << std::endl;
        if (!journalBindingTest()) return 66;
        std::cout << "MT_JOURNAL_BINDING_OK" << std::endl;
        if (!worldRecoveryTest()) return 65;
        std::cout << "MT_WORLD_RECOVERY_PLAN_OK" << std::endl;
        if (!cellProgressTest()) return 65;
        std::cout << "MT_CELL_PROGRESS_PLAN_OK" << std::endl;
        if (!globalSyncTest()) return 65;
        std::cout << "MT_GLOBAL_SYNC_PLAN_OK" << std::endl;
        if (!regionalWeatherTest()) return 65;
        std::cout << "MT_REGION_WEATHER_PLAN_OK" << std::endl;
        if (!worldTimeTest()) return 65;
        std::cout << "MT_WORLD_TIME_PLAN_OK" << std::endl;
        if (!worldFoundationTest()) return 65;
        std::cout << "MT_WORLD_FOUNDATION_OK" << std::endl;
        if (!questStabilityTest()) return 65;
        std::cout << "MT_QUEST_STABILITY_OK" << std::endl;
        if (!questAuthorityTest()) return 65;
        std::cout << "MT_QUEST_AUTHORITY_PLAN_OK" << std::endl;
        if (!questRewardTest()) return 65;
        std::cout << "MT_QUEST_REWARD_PLAN_OK" << std::endl;
        if (!journalCodecTest()) return 65;
        std::cout << "MT_JOURNAL_CODEC_OK" << std::endl;
        if (!objectStabilityTest()) return 64;
        std::cout << "MT_OBJECT_STABILITY_OK" << std::endl;
        if (!objectAuthorityTest()) return 63;
        std::cout << "MT_OBJECT_AUTHORITY_OK" << std::endl;
        if (!objectLifecycleTest()) return 62;
        std::cout << "MT_OBJECT_LIFECYCLE_OK" << std::endl;
        if (!objectTransformTest()) return 61;
        std::cout << "MT_OBJECT_TRANSFORM_OK" << std::endl;
        if (!activationSnapshotTest()) return 60;
        std::cout << "MT_ACTIVATION_CODEC_OK" << std::endl;
        if (!groundItemTest()) return 59;
        std::cout << "MT_GROUND_ITEM_CODEC_OK" << std::endl;
        if (!containerSnapshotTest()) return 58;
        std::cout << "MT_CONTAINER_CODEC_DELTA_OK" << std::endl;
        if (!doorSnapshotTest()) return 57;
        std::cout << "MT_DOOR_CODEC_STEP_OK" << std::endl;
        if (!doorRequestTest()) return 107;
        std::cout << "MT_DOOR_REQUEST_CODEC_OK" << std::endl;
        if (!objectBindingTest()) return 56;
        std::cout << "MT_OBJECT_BINDING_OK" << std::endl;
        if (!objectCodecTest()) return 55;
        std::cout << "MT_OBJECT_CODEC_OK" << std::endl;
        if (!npcStabilityTest()) return 54;
        std::cout << "MT_NPC_STABILITY_OK" << std::endl;
        if (!npcCellScopeTest()) return 53;
        std::cout << "MT_NPC_CELL_SCOPE_OK" << std::endl;
        if (!npcCombatTest()) return 52;
        std::cout << "MT_NPC_COMBAT_OK" << std::endl;
        if (!npcTargetCodecTest()) return 113;
        std::cout << "MT_NPC_TARGET_CODEC_OK" << std::endl;
        if (!npcStatisticsTest()) return 51;
        std::cout << "MT_NPC_STATISTICS_OK" << std::endl;
        if (!npcLifecycleTest()) return 50;
        std::cout << "MT_NPC_LIFECYCLE_OK" << std::endl;
        if (!npcAnimationCodecTest()) return 48;
        std::cout << "MT_NPC_ANIMATION_CODEC_OK" << std::endl;
        if (!npcTransformTest()) return 47;
        std::cout << "MT_NPC_TRANSFORM_OK" << std::endl;
        if (!mwmp::npcPoseTimelineSelfTest()) return 108;
        std::cout << "MT_NPC_POSE_TIMELINE_OK" << std::endl;
        if (!mwmp::npcCombatClaimSelfTest() || !npcCombatClaimCodecTest()) return 109;
        std::cout << "MT_NPC_COMBAT_CLAIM_OK" << std::endl;
        if (!mwmp::remoteActorDirectorySelfTest()) return 110;
        std::cout << "MT_REMOTE_ACTOR_DIRECTORY_OK" << std::endl;
        if (!mwmp::deferredNpcHitSelfTest()) return 111;
        std::cout << "MT_DEFERRED_NPC_HIT_OK" << std::endl;
        if (!npcBindingTest()) return 29;
        std::cout << "MT_NPC_BINDING_OK" << std::endl;
        if (!interactionCodecTest()) return 28;
        std::cout << "MT_INTERACTION_CODEC_OK" << std::endl;
        if (!cellCodecTest()) return 27;
        std::cout << "MT_CELL_CODEC_OK" << std::endl;
        if (!statisticsCodecTest()) return 25;
        std::cout << "MT_STATISTICS_CODEC_OK" << std::endl;
        mwmp::ClientSession session;
        if (session.connect(port, {{"MT-test.esm", 3421780262u}}, first ? "SnapshotA" : "SnapshotB") != 0)
            return 20;
        // Bound the admission/dialogue barrier independently of the gameplay scenario.
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        bool gameplayStarted = false;
        auto next = std::chrono::steady_clock::now();
        auto seenAt = deadline;
        bool seen = false;
        unsigned sent = 0;
        bool statisticsInitial = false, statisticsChanged = false, statisticsFinal = false, statisticsAck = false;
        bool sawExterior = false, sawInteriorReturn = false;
        bool sawRoster = false, sawPeerJoin = false, sawPeerLeave = false;
        bool chatSent = false, ownChat = false, peerChat = false;
        bool npcSent = false, npcSeen = false, npcRunSent = false, npcRunSeen = false;
        bool objectSent = false, objectChangedSent = false, objectSeen = false, objectChangedSeen = false;
        mwmp::ObjectState chest{0, 88, "mt-container-fixture", mwmp::ObjectKind::Container};
        chest.container = {true, {{"mt-item-a", 5}, {"mt-item-b", 2}}};
        auto chestChanged = chest; chestChanged.container = {true, {{"mt-item-a", 2}, {"mt-item-c", 4}}};
        mwmp::ObjectState ground{0, 99, "mt-ground-fixture", mwmp::ObjectKind::GroundItem};
        auto groundTaken = ground; groundTaken.count = 0;
        mwmp::ObjectState dropped{-1, 100, "mt-drop-fixture", mwmp::ObjectKind::GroundItem, true, 2};
        mwmp::ObjectState spawned{-1, 102, "mt-spawn-fixture", mwmp::ObjectKind::Activator};
        bool objectDespawnSent = false, objectSpawnSeen = false, objectDespawnSeen = false;
        bool objectConflictSent = false, objectHandoffSeen = false, objectSuppressionSeen = false;
        bool objectStaleClaimSent = false, objectStaleRejected = false;
        auto objectHandoffAt = deadline;
        auto nextObjectClaim = std::chrono::steady_clock::now();
        mwmp::ObjectState activator{0, 101, "mt-activator-fixture", mwmp::ObjectKind::Activator};
        auto activated = activator; activated.activationRevision = 1; activated.enabled = false;
        chestChanged.position = {80.f, 12.f, 4.f};
        chestChanged.rotation = {0.f, 0.f, 1.25f};
        bool objectTransformSeen = false;
        mwmp::ActivationObservations activationTracker;
        bool activationSeen = false;
        mwmp::ObjectState object{0, 77, "mt-object-fixture", mwmp::ObjectKind::Door, true, 1, {10.f,20.f,30.f}};
        object.door = {true, false, true, 50, mwmp::DoorMotion::Idle, 0.f};
        auto objectChanged = object; objectChanged.rotation[2] = 1.f;
        objectChanged.door = {true, false, false, -50, mwmp::DoorMotion::Opening, 1.f};
        // A new publisher starts its own activation counter. Static item and
        // container state must match the last accepted historical observation.
        auto handoffActivated = activated;
        handoffActivated.activationRevision = 0;
        const std::vector<mwmp::ObjectState> handoffObjects{objectChanged, chestChanged, groundTaken, handoffActivated};
        bool conflictSent = false, handoffSeen = false, reclaimSeen = false;
        bool neighborSent = false, multiCellSeen = false, suppressionSeen = false;
        const auto npcExterior = mwmp::PlayerCell::exterior("sys::default", -2, 5);
        const auto npcNeighbor = mwmp::PlayerCell::exterior("sys::default", -1, 5);
        auto handoffAt = deadline;
        auto nextClaim = std::chrono::steady_clock::now();
        const mwmp::NpcState npc{0, 42, "mt-npc-fixture", {10.f, 20.f, 30.f}, {0.f, 0.f, 1.f}, mwmp::MotionGroup::WalkForward, 0.75f, npcStatisticsFixture(), {true, "spellcast", "self start", "self stop", 0.25f, 1.f}};
        auto npcRun = npc;
        npcRun.motion = mwmp::MotionGroup::RunForward;
        npcRun.motionSpeed = 1.5f;
        npcRun.statistics.dynamics[0].current = 70.f;
        npcRun.statistics.dynamics[1].current = 30.f;
        npcRun.statistics.dynamics[2].current = 100.f;
        npcRun.statistics.attributes[0].damage = 3.f;
        npcRun.combat.phase = 0.75f;
        auto npcHandoff = npcRun;
        npcHandoff.motion = mwmp::MotionGroup::Idle;
        npcHandoff.motionSpeed = 1.f;
        auto npcReclaim = npc;
        npcReclaim.position[0] = 50.f;
        const std::string ownName = first ? "SnapshotA" : "SnapshotB";
        const std::string peerName = first ? "SnapshotB" : "SnapshotA";
        const std::string ownText = first ? "Hello from A" : "Hello from B";
        const std::string peerText = first ? "Hello from B" : "Hello from A";
        bool inventoryInitial = false, inventoryChanged = false;
        bool inventoryRemoved = false, inventoryAck = false;
        bool journalInitial = false, journalChanged = false, journalFinal = false, journalAck = false;
        bool authoritySeen = false;
        bool worldSeen = false;
        bool regionWeatherSeen = false;
        bool globalSyncSeen = false;
        bool cellProgressSeen = false;
        bool dialogueOpened = false, dialogueTopicSeen = false, dialogueTopicChanged = false, dialogueClosed = false, dialogueAck = false;
        bool dialogueChoiceOffered = false, dialogueChoiceSelected = false, dialogueChoiceAck = false;
        auto inventoryStarted = deadline;
        const std::string ownItem = first ? "mt-item-a" : "mt-item-b";
        const std::string peerItem = first ? "mt-item-b" : "mt-item-a";
        const std::string peerExtra = first ? "mt-extra-b" : "mt-extra-a";
        const std::string ownExtra = first ? "mt-extra-a" : "mt-extra-b";
        const float local = first ? 100.f : 200.f;
        const float expected = first ? 200.f : 100.f;
        mwmp::PlayerAppearance appearance;
        appearance.race = first ? "MT-race-a" : "MT-race-b";
        appearance.head = first ? "MT-head-a" : "MT-head-b";
        appearance.hair = first ? "MT-hair-a" : "MT-hair-b";
        appearance.male = first;
        appearance.equipment[8] = first ? "MT-shirt-a" : "MT-shirt-b";
        appearance.equipment[16] = first ? "MT-held-a" : "MT-held-b";
        appearance.equipment[17] = first ? "MT-left-a" : "MT-left-b";
        appearance.equipment[18] = first ? "MT-ammo-a" : "MT-ammo-b";
        appearance.rightHandShown = first;
        appearance.leftHandShown = !first;
        mwmp::PlayerMotion motion;
        motion.group = first ? mwmp::MotionGroup::RunForward : mwmp::MotionGroup::SneakLeft;
        motion.speed = first ? 1.25f : 0.75f;
        motion.headYaw = first ? 0.25f : -0.5f;
        motion.headPitch = 0.125f;
        motion.upperBodyYaw = 0.25f;
        motion.legsYaw = -0.25f;
        motion.bodyPitch = 0.125f;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (!session.poll()) return 21;
            const auto now = std::chrono::steady_clock::now();
            if (now >= next)
            {
                ++sent;
                if (!gameplayStarted && sawRoster && ownChat && peerChat && session.worldReplayReady()
                    && dialogueOpened && dialogueTopicSeen && dialogueTopicChanged && dialogueChoiceOffered
                    && dialogueChoiceSelected && dialogueChoiceAck && dialogueClosed && dialogueAck)
                {
                    gameplayStarted = true;
                    inventoryStarted = now;
                    deadline = now + std::chrono::seconds(12);
                    std::cout << "MT_SNAPSHOT_DIALOGUE_BARRIER_OK " << (first ? "A" : "B") << std::endl;
                }
                const auto cellAge = gameplayStarted ? now - inventoryStarted : std::chrono::steady_clock::duration::zero();
                const auto cell = cellAge >= std::chrono::milliseconds(1800) && cellAge < std::chrono::milliseconds(3600)
                    ? mwmp::PlayerCell::exterior("sys::default", first ? -2 : 3, 5)
                    : mwmp::PlayerCell::interior("MT-probe-cell");
                if (!session.publishSnapshot(cell, {local + static_cast<float>(sent), 20.f, 30.f},
                                             {0.f, 0.f, 1.f}, appearance, motion)) return 22;
                if (!gameplayStarted)
                {
                    // A leads each dialogue phase; B replies only after observing that phase.
                    // A waits for B's reply before advancing. Neither peer can skip a phase
                    // merely because the other process started late or a poll was delayed.
                    if (sawRoster && ownChat && peerChat && session.worldReplayReady()
                        && (first || dialogueChoiceOffered))
                    {
                        const bool close = first ? dialogueTopicChanged : dialogueClosed;
                        const bool topic = first ? dialogueChoiceSelected : dialogueTopicChanged;
                        const bool select = first ? dialogueChoiceOffered : dialogueChoiceSelected;
                        mwmp::DialogueValues dialogue;
                        if (!close)
                        {
                            dialogue = {true, cell, 0, first ? 42u : 43u, first ? "npc-a" : "npc-b",
                                topic ? (first ? "advice-a" : "advice-b") : (first ? "rumors-a" : "rumors-b"), {}};
                            if (!topic)
                                dialogue.choices = select ? mwmp::DialogueChoiceState{false, true, {}, 1, first ? 0 : 7}
                                    : mwmp::DialogueChoiceState{true, true, {0, 7}, 0, 0};
                        }
                        if (!session.publishDialogue(dialogue)) return 69;
                    }
                }
                else
                {
                    const auto age = now - inventoryStarted;
                    mwmp::InventoryItems items;
                    if (age < std::chrono::milliseconds(1800)) items.emplace(ownItem, 3u);
                    else if (age < std::chrono::milliseconds(3600))
                    {
                        items.emplace(ownItem, 7u);
                        items.emplace(ownExtra, 1u);
                    }
                    if (!session.publishInventory(items)) return 24;
                    const unsigned stage = age < std::chrono::milliseconds(1800) ? 0u
                        : age < std::chrono::milliseconds(3600) ? 1u : 2u;
                    if (!session.publishStatistics(statisticsFixture(first, stage))) return 26;
                    if (!session.publishJournal(journalFixture(first, stage))) return 65;
                    if (!session.publishWorld({stage ? 13 : 12, stage == 0 ? 23.f : stage == 1 ? 0.f : 6.f, 30.f, 1, 2, 0.25f})) return 65;
                    if (cell.kind == mwmp::CellKind::Exterior && !session.publishRegionWeather(cell, first ? "mt-region-a" : "mt-region-b", first ? 4 : 6)) return 65;
                    const auto& globalState = session.sharedGlobals();
                    if (session.sharedWorld().owner && session.isLocalPlayer(session.sharedWorld().owner)
                        && (!globalState.owner || session.isLocalPlayer(globalState.owner)))
                    {
                        const auto values = globalState.revision && !globalState.owner ? globalState.values : globalFixture(stage);
                        if (!session.publishGlobals(values)) return 65;
                    }
                    if (first && stage == 1 && !neighborSent)
                    {
                        neighborSent = session.publishNpcs(npcExterior, {}, true)
                            && session.publishNpcs(npcNeighbor, {}, true);
                    }
                    if (first && stage == 1 && neighborSent && !suppressionSeen)
                    {
                        session.publishNpcs(npcExterior, {}, true);
                        suppressionSeen = session.npcSuppressedCount() > 0;
                    }
                    if (first && stage == 2 && !objectSent)
                        objectSent = session.publishObjects(cell, {object, chest, ground, activator}, true);
                    else if (first && objectSent && !objectChangedSent && age >= std::chrono::milliseconds(4300))
                        objectChangedSent = session.publishObjects(cell, {objectChanged, chestChanged, groundTaken, dropped, activated, spawned}, true);
                    else if (first && objectChangedSent && !objectDespawnSent && age >= std::chrono::milliseconds(5200))
                        objectDespawnSent = session.publishObjects(cell, {objectChanged, chestChanged, groundTaken, activated}, true);
                    if (!first && objectDespawnSeen && !objectHandoffSeen && now >= nextObjectClaim)
                    {
                        if (!objectConflictSent && session.hasRemoteObjectAuthority(cell))
                            objectConflictSent = session.publishObjects(cell, {}, false);
                        else if (objectConflictSent && !session.hasRemoteObjectAuthority(cell) && session.objectAuthorityReleases())
                        {
                            if (!objectStaleClaimSent)
                            {
                                // Deliberately submit an incomplete stale observation AFTER
                                // the old lease is released. The archive fence must deny it.
                                objectStaleClaimSent = session.publishObjects(cell, {}, false);
                            }
                            else
                            {
                                if (!objectStaleRejected)
                                {
                                    if (session.hasLocalObjectAuthority(cell))
                                    {
                                        std::cerr << "MT_OBJECT_STALE_CLAIM_UNEXPECTEDLY_ACCEPTED" << std::endl;
                                        return 23;
                                    }
                                    objectStaleRejected = true;
                                }
                                // Simulate a reconciled native observation, not a blank room.
                                session.publishObjects(cell, handoffObjects, true);
                            }
                        }
                        nextObjectClaim = now + std::chrono::milliseconds(500);
                    }
                    if (first && objectDespawnSent && !objectSuppressionSeen && session.hasLocalObjectAuthority(cell))
                    {
                        session.publishObjects(cell, {objectChanged, chestChanged, groundTaken, activated}, true, true);
                        objectSuppressionSeen = session.objectSuppressedCount() > 0;
                    }
                    if (first && stage == 2 && !npcSent)
                        npcSent = session.publishNpcs(cell, {npc});
                    else if (first && npcSent && !npcRunSent && age >= std::chrono::milliseconds(4300))
                        npcRunSent = session.publishNpcs(cell, {npcRun});
                    if (!first && npcRunSeen && !handoffSeen && now >= nextClaim)
                    {
                        if (!conflictSent && session.hasRemoteNpcAuthority(cell))
                        {
                            conflictSent = session.publishNpcs(cell, {npcHandoff});
                            nextClaim = now + std::chrono::milliseconds(250);
                        }
                        else if (conflictSent && !session.hasRemoteNpcAuthority(cell))
                        {
                            session.publishNpcs(cell, {npcHandoff});
                            nextClaim = now + std::chrono::milliseconds(250);
                        }
                    }
                    if (first && handoffSeen && sawPeerLeave && !reclaimSeen && now >= nextClaim)
                    {
                        session.publishNpcs(cell, {npcReclaim});
                        nextClaim = now + std::chrono::milliseconds(250);
                    }
                }
                next = now + std::chrono::milliseconds(100);
            }
            if (session.roster().size() == 2)
            {
                bool own = false, other = false;
                for (const auto& [id, person] : session.roster())
                {
                    own |= person.name == ownName;
                    other |= person.name == peerName;
                }
                sawRoster |= own && other;
                if (sawRoster && !chatSent) chatSent = session.sendChat(ownText);
            }
            for (const auto& event : session.takeInteractionEvents())
            {
                using Kind = mwmp::ClientSession::InteractionEvent::Kind;
                if (event.kind == Kind::Joined && event.identity.name == peerName) sawPeerJoin = true;
                if (event.kind == Kind::Left && event.identity.name == peerName) sawPeerLeave = true;
                if (event.kind == Kind::Chat && event.identity.name == ownName && event.text == ownText) ownChat = true;
                if (event.kind == Kind::Chat && event.identity.name == peerName && event.text == peerText) peerChat = true;
            }
            for (const auto& [key, batch] : session.objectSnapshots())
                if (batch.cell == mwmp::PlayerCell::interior("MT-probe-cell") && batch.complete
                    && session.isLocalPlayer(key.first) == first)
                {
                    mwmp::ObjectBindingIndex<int> index;
                    index.add(object.contentFile, object.reference, object.baseId, object.kind, 17);
                    index.add(chest.contentFile, chest.reference, chest.baseId, chest.kind, 18);
                    index.add(ground.contentFile, ground.reference, ground.baseId, ground.kind, 19);
                    index.add(activator.contentFile, activator.reference, activator.baseId, activator.kind, 20);
                    mwmp::ObjectCellClaims claims; claims.add(batch);
                    bool matched = false, chestMatched = false, groundMatched = false;
                    const auto summary = mwmp::bindObjectBatch(batch.cell, batch, index, claims,
                        [&](int handle, const mwmp::ObjectState& value) {
                            if (handle == 17)
                            {
                                matched = value == object || value == objectChanged;
                                return !mwmp::sameObjectState(object, value);
                            }
                            if (handle == 18)
                            {
                                const auto plan = mwmp::planContainerDelta(chest.container, value.container);
                                chestMatched = plan && (value == chest || (value == chestChanged
                                    && *plan == mwmp::ContainerDelta{{"mt-item-a", -3}, {"mt-item-b", -2}, {"mt-item-c", 4}}));
                                return !mwmp::sameObjectState(chest, value);
                            }
                            if (handle == 19)
                            {
                                groundMatched = mwmp::staticGroundCountAllowed(ground, value);
                                return value != ground;
                            }
                            if (handle == 20)
                            {
                                const auto delta = activationTracker.observe(key.first, batch.cell, value);
                                activationSeen |= delta == 1 && value == activated;
                                return value.enabled != activator.enabled;
                            }
                            return true;
                        });
                    objectSeen |= matched && chestMatched && groundMatched && summary.matched == 4 && summary.different == 0
                        && batch.objects == std::vector<mwmp::ObjectState>{object, chest, ground, activator};
                    for (const auto& value : batch.objects)
                        if (value == chestChanged)
                        {
                            const auto corrected = mwmp::correctObjectTransform(batch.cell,
                                {chest.position, chest.rotation}, value, 0.1f);
                            objectTransformSeen |= corrected && corrected->position[0] > chest.position[0]
                                && corrected->position[0] < value.position[0] && corrected->rotation[2] > 0.f
                                && corrected->rotation[2] < value.rotation[2];
                        }
                    objectChangedSeen |= matched && chestMatched && groundMatched && summary.matched == 4 && summary.different == 4
                        && !mwmp::groundReplicaGone(batch, dropped.reference, dropped.baseId)
                        && batch.objects == std::vector<mwmp::ObjectState>{objectChanged, chestChanged, groundTaken, dropped, activated, spawned};
                    objectSpawnSeen |= objectChangedSeen && !mwmp::generatedObjectGone(batch, spawned.reference, spawned.kind, spawned.baseId);
                    objectDespawnSeen |= objectSpawnSeen && batch.complete
                        && mwmp::generatedObjectGone(batch, spawned.reference, spawned.kind, spawned.baseId)
                        && mwmp::generatedObjectGone(batch, dropped.reference, dropped.kind, dropped.baseId)
                        && batch.objects == std::vector<mwmp::ObjectState>{objectChanged, chestChanged, groundTaken, activated};
                }
            for (const auto& [key, batch] : session.objectSnapshots())
                if (batch.cell == mwmp::PlayerCell::interior("MT-probe-cell") && batch.complete
                    && batch.objects == handoffObjects
                    && session.isLocalPlayer(key.first) != first && session.isObjectSnapshotFresh(key)
                    && (first || (objectStaleRejected && session.hasLocalObjectAuthority(batch.cell))))
                {
                    if (!objectHandoffSeen) objectHandoffAt = now;
                    objectHandoffSeen = true;
                }
            for (const auto& [key, batch] : session.npcSnapshots())
                if (batch.cell == npcExterior && session.npcSnapshots().contains({key.first, npcNeighbor}))
                    multiCellSeen = true;
            for (const auto& [owner, batch] : session.npcSnapshots())
                if (batch.cell == mwmp::PlayerCell::interior("MT-probe-cell")
                    && (batch.actors == std::vector<mwmp::NpcState>{npc}
                        || batch.actors == std::vector<mwmp::NpcState>{npcRun}))
                {
                    mwmp::NpcBindingIndex<int> index;
                    index.add(0, 42, "mt-npc-fixture", 17);
                    bool matched = false;
                    const auto summary = mwmp::bindNpcBatch(batch.cell, batch, index,
                        [&](int handle, const mwmp::NpcState& value) {
                            const auto corrected = mwmp::correctNpcTransform(batch.cell, {}, value, 0.1f);
                            matched = handle == 17 && (value == npc || value == npcRun) && corrected
                                && corrected->position[0] > 0.f && corrected->position[0] < value.position[0];
                        });
                    npcSeen |= matched && summary.matched == 1 && batch.actors.front() == npc;
                    npcRunSeen |= matched && summary.matched == 1 && batch.actors.front() == npcRun;
                }
            for (const auto& [owner, batch] : session.npcSnapshots())
            {
                if (batch.cell != mwmp::PlayerCell::interior("MT-probe-cell") || batch.actors.size() != 1) continue;
                if (batch.actors.front() == npcHandoff)
                {
                    if (session.isLocalPlayer(owner.first) == first) return 49;
                    if (!handoffSeen)
                    {
                        handoffSeen = true;
                        handoffAt = now;
                    }
                }
                if (first && session.isLocalPlayer(owner.first) && batch.actors.front() == npcReclaim)
                    reclaimSeen = true;
            }
            const auto& remote = session.remoteSnapshots();
            for (const auto& [guid, value] : remote)
            {
                if (seen && value.cell == mwmp::PlayerCell::exterior("sys::default", first ? 3 : -2, 5))
                    sawExterior = true;
                if (sawExterior && value.cell == mwmp::PlayerCell::interior("MT-probe-cell"))
                    sawInteriorReturn = true;
                if (value.sequence >= 2 && value.cell == mwmp::PlayerCell::interior("MT-probe-cell")
                    && value.position[0] == expected + static_cast<float>(value.sequence)
                    && value.position[1] == 20.f && value.position[2] == 30.f
                    && value.rotation[2] == 1.f && value.appearance.race == (first ? "MT-race-b" : "MT-race-a")
                    && value.appearance.head == (first ? "MT-head-b" : "MT-head-a")
                    && value.appearance.hair == (first ? "MT-hair-b" : "MT-hair-a")
                    && value.appearance.male != first
                    && value.appearance.equipment[8] == (first ? "MT-shirt-b" : "MT-shirt-a")
                    && value.appearance.equipment[16] == (first ? "MT-held-b" : "MT-held-a")
                    && value.appearance.equipment[17] == (first ? "MT-left-b" : "MT-left-a")
                    && value.appearance.equipment[18] == (first ? "MT-ammo-b" : "MT-ammo-a")
                    && value.appearance.rightHandShown != first && value.appearance.leftHandShown == first
                    && value.motion.group == (first ? mwmp::MotionGroup::SneakLeft : mwmp::MotionGroup::RunForward)
                    && value.motion.speed == (first ? 0.75f : 1.25f)
                    && value.motion.headYaw == (first ? -0.5f : 0.25f)
                    && value.motion.headPitch == 0.125f && value.motion.upperBodyYaw == 0.25f
                    && value.motion.legsYaw == -0.25f && value.motion.bodyPitch == 0.125f && !seen)
                {
                    seen = true;
                    seenAt = now;
                    std::cout << "MT_PLAYER_REMOTE_UPDATE_OK " << (first ? "A" : "B") << std::endl;
                }
            }
            for (const auto& [guid, inv] : session.remoteInventories())
            {
                if (inv.items == mwmp::InventoryItems{{peerItem, 3u}}) inventoryInitial = true;
                if (inventoryInitial && inv.items == mwmp::InventoryItems{{peerItem, 7u}, {peerExtra, 1u}})
                    inventoryChanged = true;
                if (inventoryChanged && inv.items.empty()) inventoryRemoved = true;
            }
            for (const auto& [guid, stats] : session.remoteStatistics())
            {
                if (stats.values == statisticsFixture(!first, 0)) statisticsInitial = true;
                if (statisticsInitial && stats.values == statisticsFixture(!first, 1)) statisticsChanged = true;
                if (statisticsChanged && stats.values == statisticsFixture(!first, 2)) statisticsFinal = true;
            }
            const auto& acceptedStats = session.acknowledgedStatistics();
            if (acceptedStats.revision >= 3 && acceptedStats.values == statisticsFixture(first, 2)) statisticsAck = true;
            for (const auto& [guid, dialogue] : session.remoteDialogues())
            {
                dialogueOpened |= session.isDialogueFresh(guid) && dialogue.values.reference == (first ? 43u : 42u);
                if (session.isDialogueFresh(guid) && dialogue.values.reference == (first ? 43u : 42u))
                {
                    dialogueTopicSeen |= dialogue.values.topicId == (first ? "rumors-b" : "rumors-a");
                    dialogueTopicChanged |= dialogueTopicSeen && dialogue.values.topicId == (first ? "advice-b" : "advice-a")
                        && dialogue.values.choices == mwmp::DialogueChoiceState{};
                    const auto& choice = dialogue.values.choices;
                    dialogueChoiceOffered |= choice.awaiting && choice.offered == std::vector<std::int32_t>{0, 7} && !choice.selection;
                    dialogueChoiceSelected |= dialogueChoiceOffered && !choice.awaiting && choice.selection == 1 && choice.selected == (first ? 7 : 0);
                }
                dialogueClosed |= dialogueOpened && !dialogue.values.active && dialogue.revision > 1 && dialogue.values.topicId.empty() && dialogue.values.choices == mwmp::DialogueChoiceState{};
            }
            const auto& choiceAck = session.acknowledgedDialogue().values.choices;
            dialogueChoiceAck |= choiceAck.selection == 1 && choiceAck.selected == (first ? 0 : 7);
            dialogueAck |= session.acknowledgedDialogue().revision > 1 && !session.acknowledgedDialogue().values.active;
            for (const auto& [guid, journal] : session.remoteJournals())
            {
                journalInitial |= journal.values == journalFixture(!first, 0);
                journalChanged |= journalInitial && journal.values == journalFixture(!first, 1);
                journalFinal |= journalChanged && journal.values == journalFixture(!first, 2);
                const auto expected = journalFixture(!first, 2);
                if (journal.values == expected && !expected.history.empty())
                {
                    const auto& stage = expected.history.back();
                    const auto authority = session.questAuthority().entries.find(stage.quest);
                    authoritySeen |= authority != session.questAuthority().entries.end() && authority->second.rewardObserved
                        && session.authorizesQuestStage(guid, journal, stage, true);
                }
            }
            const auto& weather = session.regionalWeather();
            const auto weatherA = weather.find("mt-region-a"), weatherB = weather.find("mt-region-b");
            regionWeatherSeen |= weatherA != weather.end() && weatherB != weather.end()
                && weatherA->second.target == 4 && weatherB->second.target == 6;
            globalSyncSeen |= session.sharedGlobals().revision && session.sharedGlobals().values == globalFixture(2);
            const auto& progress = session.cellProgress();
            const auto historical = progress.find(mwmp::PlayerCell::interior("MT-probe-cell"));
            if (historical != progress.end() && historical->second.visits >= 4 && historical->second.archive
                && progress.contains(mwmp::PlayerCell::exterior("sys::default", -2, 5))
                && progress.contains(mwmp::PlayerCell::exterior("sys::default", 3, 5)))
            {
                const auto& objects = historical->second.archive->objects;
                cellProgressSeen |= objects.size() == 4 && std::all_of(objects.begin(), objects.end(), [](const auto& value) {
                    return value.contentFile >= 0 && !value.activationRevision;
                }) && std::any_of(objects.begin(), objects.end(), [](const auto& value) {
                    return value.reference == 99 && value.count == 0;
                });
            }
            const auto& sharedWorld = session.sharedWorld();
            worldSeen |= sharedWorld.revision && sharedWorld.owner && sharedWorld.values == mwmp::WorldValues{13, 6.f, 30.f, 1, 2, 0.25f};
            journalAck |= session.acknowledgedJournal().values == journalFixture(first, 2);
            const auto& accepted = session.acknowledgedInventory();
            if (accepted.revision >= 3 && accepted.items.empty()) inventoryAck = true;
            if (gameplayStarted && !first && seen && objectConflictSent && objectStaleRejected && objectHandoffSeen && session.objectAuthorityReleases()
                && now - objectHandoffAt > std::chrono::milliseconds(500) && objectSpawnSeen && objectDespawnSeen && objectTransformSeen && activationSeen && objectSeen && objectChangedSeen && multiCellSeen && npcSeen && npcRunSeen && conflictSent && handoffSeen
                && session.npcExpiredCount() > 0
                && now - handoffAt > std::chrono::milliseconds(500) && sawRoster && sawPeerJoin && ownChat && peerChat
                && dialogueOpened && dialogueTopicSeen && dialogueTopicChanged && dialogueChoiceOffered && dialogueChoiceSelected && dialogueChoiceAck && dialogueClosed && dialogueAck && journalFinal && journalAck && authoritySeen && worldSeen && regionWeatherSeen && globalSyncSeen && cellProgressSeen && sawInteriorReturn && inventoryRemoved && inventoryAck && statisticsFinal && statisticsAck
                && now - inventoryStarted > std::chrono::milliseconds(4800))
            {
                std::cout << "MT_OBJECT_STALE_CLAIM_REJECTED B" << std::endl;
                std::cout << "MT_OBJECT_AUTHORITY_HANDOFF_OK B" << std::endl;
                std::cout << "MT_OBJECT_LIFECYCLE_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_OBJECT_TRANSFORM_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_ACTIVATION_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_GROUND_ITEM_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_CONTAINER_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_DOOR_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_OBJECT_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_NPC_CACHE_EXPIRY_OK B" << std::endl;
                std::cout << "MT_NPC_MULTICELL_OK B" << std::endl;
                std::cout << "MT_NPC_AUTHORITY_HANDOFF_OK B" << std::endl;
                std::cout << "MT_NPC_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_INTERACTION_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_CELL_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_STATISTICS_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_DIALOGUE_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_JOURNAL_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_QUEST_REWARD_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_QUEST_AUTHORITY_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_WORLD_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_REGION_WEATHER_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_GLOBAL_SYNC_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_CELL_PROGRESS_ROUNDTRIP_OK B" << std::endl;
                std::cout << "MT_INVENTORY_ROUNDTRIP_OK B" << std::endl;
                session.disconnect();
                return 0;
            }
            if (gameplayStarted && first && seen && objectSuppressionSeen && objectHandoffSeen && session.objectAuthorityReleases() && objectSpawnSeen && objectDespawnSeen && objectTransformSeen && activationSeen && objectSeen && objectChangedSeen && multiCellSeen && suppressionSeen && npcSeen && npcRunSeen && handoffSeen && reclaimSeen && sawRoster && sawPeerJoin && sawPeerLeave && ownChat && peerChat && session.roster().size() == 1
                && dialogueOpened && dialogueTopicSeen && dialogueTopicChanged && dialogueChoiceOffered && dialogueChoiceSelected && dialogueChoiceAck && dialogueClosed && dialogueAck && journalFinal && journalAck && authoritySeen && worldSeen && regionWeatherSeen && globalSyncSeen && cellProgressSeen && sawInteriorReturn && inventoryRemoved && inventoryAck && statisticsFinal && statisticsAck
                && remote.empty() && session.remoteInventories().empty() && session.remoteStatistics().empty() && session.remoteJournals().empty() && session.remoteDialogues().empty())
            {
                std::cout << "MT_OBJECT_TRAFFIC_SUPPRESSION_OK A" << std::endl;
                std::cout << "MT_OBJECT_AUTHORITY_HANDOFF_OK A" << std::endl;
                std::cout << "MT_OBJECT_LIFECYCLE_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_OBJECT_TRANSFORM_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_ACTIVATION_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_GROUND_ITEM_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_CONTAINER_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_DOOR_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_OBJECT_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_NPC_TRAFFIC_SUPPRESSION_OK A" << std::endl;
                std::cout << "MT_NPC_MULTICELL_OK A" << std::endl;
                std::cout << "MT_NPC_AUTHORITY_RECLAIM_OK A" << std::endl;
                std::cout << "MT_NPC_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_INTERACTION_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_CELL_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_STATISTICS_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_DIALOGUE_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_JOURNAL_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_QUEST_REWARD_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_QUEST_AUTHORITY_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_WORLD_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_REGION_WEATHER_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_GLOBAL_SYNC_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_CELL_PROGRESS_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_INVENTORY_ROUNDTRIP_OK A" << std::endl;
                std::cout << "MT_PLAYER_REMOTE_LEAVE_OK A" << std::endl;
                session.disconnect();
                return 0;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        // Preserve the full success criteria; report missing evidence at timeout.
        std::cerr << "MT_SNAPSHOT_PROBE_TIMEOUT " << (first ? "A" : "B") << std::endl;
        const auto require = [](const char* name, bool passed) {
            if (!passed) std::cerr << "MT_SNAPSHOT_MISSING " << name << std::endl;
        };
        require("seen", seen);
        require("objectHandoffSeen", objectHandoffSeen);
        require("objectSpawnSeen", objectSpawnSeen);
        require("objectDespawnSeen", objectDespawnSeen);
        require("objectTransformSeen", objectTransformSeen);
        require("activationSeen", activationSeen);
        require("objectSeen", objectSeen);
        require("objectChangedSeen", objectChangedSeen);
        require("multiCellSeen", multiCellSeen);
        require("npcSeen", npcSeen);
        require("npcRunSeen", npcRunSeen);
        require("handoffSeen", handoffSeen);
        require("sawRoster", sawRoster);
        require("sawPeerJoin", sawPeerJoin);
        require("ownChat", ownChat);
        require("peerChat", peerChat);
        require("gameplayStarted", gameplayStarted);
        require("dialogueOpened", dialogueOpened);
        require("dialogueTopicSeen", dialogueTopicSeen);
        require("dialogueTopicChanged", dialogueTopicChanged);
        require("dialogueChoiceOffered", dialogueChoiceOffered);
        require("dialogueChoiceSelected", dialogueChoiceSelected);
        require("dialogueChoiceAck", dialogueChoiceAck);
        require("dialogueClosed", dialogueClosed);
        require("dialogueAck", dialogueAck);
        require("journalFinal", journalFinal);
        require("journalAck", journalAck);
        require("authoritySeen", authoritySeen);
        require("worldSeen", worldSeen);
        require("regionWeatherSeen", regionWeatherSeen);
        require("globalSyncSeen", globalSyncSeen);
        require("cellProgressSeen", cellProgressSeen);
        require("sawInteriorReturn", sawInteriorReturn);
        require("inventoryRemoved", inventoryRemoved);
        require("inventoryAck", inventoryAck);
        require("statisticsFinal", statisticsFinal);
        require("statisticsAck", statisticsAck);
        require("objectAuthorityReleases", session.objectAuthorityReleases() > 0);
        if (first)
        {
            require("objectSuppressionSeen", objectSuppressionSeen);
            require("suppressionSeen", suppressionSeen);
            require("reclaimSeen", reclaimSeen);
            require("sawPeerLeave", sawPeerLeave);
            require("session.roster().size() == 1", session.roster().size() == 1);
            require("session.remoteSnapshots().empty()", session.remoteSnapshots().empty());
            require("session.remoteInventories().empty()", session.remoteInventories().empty());
            require("session.remoteStatistics().empty()", session.remoteStatistics().empty());
            require("session.remoteJournals().empty()", session.remoteJournals().empty());
            require("session.remoteDialogues().empty()", session.remoteDialogues().empty());
        }
        else
        {
            require("objectConflictSent", objectConflictSent);
            require("objectStaleClaimSent", objectStaleClaimSent);
            require("objectStaleRejected", objectStaleRejected);
            require("conflictSent", conflictSent);
            require("session.npcExpiredCount() > 0", session.npcExpiredCount() > 0);
            require("std::chrono::steady_clock::now() - objectHandoffAt > std::chrono::milliseconds(500)", std::chrono::steady_clock::now() - objectHandoffAt > std::chrono::milliseconds(500));
            require("std::chrono::steady_clock::now() - handoffAt > std::chrono::milliseconds(500)", std::chrono::steady_clock::now() - handoffAt > std::chrono::milliseconds(500));
            require("std::chrono::steady_clock::now() - inventoryStarted > std::chrono::milliseconds(4800)", std::chrono::steady_clock::now() - inventoryStarted > std::chrono::milliseconds(4800));
        }
        std::cerr << "MT_SNAPSHOT_STATE replay=" << session.worldReplayReady()
            << " worldRevision=" << session.sharedWorld().revision
            << " globalsRevision=" << session.sharedGlobals().revision
            << " weatherRegions=" << session.regionalWeather().size()
            << " progressCells=" << session.cellProgress().size()
            << " questRevision=" << session.questAuthority().revision
            << " questEntries=" << session.questAuthority().entries.size() << std::endl;
        return 23;
    }
}

int mwmp::runClientConnectionCheck(int argc, char** argv)
{
    try
    {
        unsigned short port{};
        if (argc == 4 && std::string_view(argv[1]) == "--mt-render-peer")
        {
            if (!parseNumber(argv[2], port)) return 1;
            return runRenderPeer(port, std::filesystem::path(argv[3]));
        }
        if ((argc == 4 || argc == 5) && std::string_view(argv[1]) == "--mt-player-probe")
        {
            if (!parseNumber(argv[2], port)) return 1;
            const std::string_view role(argv[3]);
            if (role == "E" || role == "F") return runLongSessionProbe(port, role == "E", argc == 5 ? argv[4] : "127.0.0.1");
            if (argc != 4) return 1;
            if (role == "C") return runSessionProbe(port);
            if (role == "D") return runWorldRecoveryProbe(port);
            if (role != "A" && role != "B") return 1;
            return runSnapshotProbe(port, role == "A");
        }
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
