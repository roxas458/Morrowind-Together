#include <limits>
#include <algorithm>
#include "Player.hpp"
#include "processors/ProcessorInitializer.hpp"
#include <RakPeer.h>
#include <Kbhit.h>

#include <components/misc/stringops.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/Packets/PacketPreInit.hpp>

#include <iostream>
#include <Script/Script.hpp>
#include <Script/API/TimerAPI.hpp>
#include <chrono>
#include <thread>
#include <csignal>

#include "Networking.hpp"
#include <components/openmw-mp/RuntimeBudget.hpp>
#include <components/openmw-mp/Packets/Object/ObjectAuthority.hpp>
#include "MasterClient.hpp"
#include "Cell.hpp"
#include "CellController.hpp"
#include "processors/PlayerProcessor.hpp"
#include "processors/ActorProcessor.hpp"
#include "processors/ObjectProcessor.hpp"
#include "processors/WorldstateProcessor.hpp"

using namespace mwmp;

Networking *Networking::sThis = 0;

static int currentMpNum = 0;
static bool dataFileEnforcementState = true;
static bool scriptErrorIgnoringState = false;
bool killLoop = false;

Networking::Networking(RakNet::RakPeerInterface *peer) : mclient(nullptr)
{
    sThis = this;
    this->peer = peer;
    players = Players::getPlayers();

    CellController::create();

    systemPacketController = new SystemPacketController(peer);
    playerPacketController = new PlayerPacketController(peer);
    actorPacketController = new ActorPacketController(peer);
    objectPacketController = new ObjectPacketController(peer);
    worldstatePacketController = new WorldstatePacketController(peer);

    // Set send stream
    systemPacketController->SetStream(0, &bsOut);
    playerPacketController->SetStream(0, &bsOut);
    actorPacketController->SetStream(0, &bsOut);
    objectPacketController->SetStream(0, &bsOut);
    worldstatePacketController->SetStream(0, &bsOut);

    running = true;
    exitCode = 0;

    Script::Call<Script::CallbackIdentity("OnServerInit")>();

    serverPassword = TES3MP_DEFAULT_PASSW;

    ProcessorInitializer();
}

Networking::~Networking()
{
    Script::Call<Script::CallbackIdentity("OnServerExit")>(false);

    CellController::destroy();

    sThis = 0;
    delete systemPacketController;
    delete playerPacketController;
    delete actorPacketController;
    delete objectPacketController;
    delete worldstatePacketController;
}

void Networking::setServerPassword(std::string password) noexcept
{
    serverPassword = password.empty() ? TES3MP_DEFAULT_PASSW : password;
}

bool Networking::isPassworded() const
{
    return serverPassword != TES3MP_DEFAULT_PASSW;
}

void Networking::processSystemPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    SystemPacket *myPacket = systemPacketController->GetPacket(packet->data[0]);

    if (packet->data[0] == ID_SYSTEM_HANDSHAKE)
    {
        myPacket->setSystem(&baseSystem);
        myPacket->Read();

        if (!myPacket->isPacketValid())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Invalid handshake packet from client at %s", packet->systemAddress.ToString());
            kickPlayer(player->guid);
            return;
        }

        if (player->isHandshaked())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Wrong handshake with client at %s", packet->systemAddress.ToString());
            kickPlayer(player->guid);
            return;
        }

        if (baseSystem.serverPassword != serverPassword)
        {
            if (isPassworded())
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Wrong server password used by client at %s",
                    packet->systemAddress.ToString());
                kickPlayer(player->guid);
                return;
            }
            else
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Client at %s tried to join using password, despite the server not being passworded",
                    packet->systemAddress.ToString());
            }
        }
        player->previewName = safePlayerName(baseSystem.playerName, player->getId());
        player->setHandshake();
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_SERVER_HANDSHAKE_OK %s", packet->systemAddress.ToString());
        return;
    }
}

void Networking::processPlayerPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    PlayerPacket *myPacket = playerPacketController->GetPacket(packet->data[0]);

    if (!player->isHandshaked())
    {
        player->incrementHandshakeAttempts();
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Have not completed handshake with client at %s", packet->systemAddress.ToString());
        LOG_APPEND(TimedLog::LOG_WARN, "- Attempts so far: %i", player->getHandshakeAttempts());

        if (player->getHandshakeAttempts() > 20)
            kickPlayer(player->guid, false);
        else if (player->getHandshakeAttempts() > 5)
            kickPlayer(player->guid, true);

        return;
    }

    if (packet->data[0] == ID_LOADED)
    {
        player->setLoadState(Player::LOADED);

        unsigned short pid = Players::getPlayer(packet->guid)->getId();
        Script::Call<Script::CallbackIdentity("OnPlayerConnect")>(pid);

        if (player->getLoadState() == Player::KICKED) // kicked inside in OnPlayerConnect
        {
            playerPacketController->GetPacket(ID_USER_DISCONNECTED)->setPlayer(Players::getPlayer(packet->guid));
            playerPacketController->GetPacket(ID_USER_DISCONNECTED)->Send(false);
            Players::deletePlayer(packet->guid);
            return;
        }
    }
    else if (packet->data[0] == ID_PLAYER_BASEINFO)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Received ID_PLAYER_BASEINFO about %s", player->npc.mName.c_str());

        myPacket->setPlayer(player);
        myPacket->Read();
        myPacket->Send(true);
    }

    if (player->getLoadState() == Player::NOTLOADED)
        return;
    else if (player->getLoadState() == Player::LOADED)
    {
        player->setLoadState(Player::POSTLOADED);
        newPlayer(packet->guid);
        return;
    }


    if (!PlayerProcessor::Process(*packet))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled PlayerPacket with identifier %i has arrived", packet->data[0]);

}

void Networking::processActorPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    if (!player->isHandshaked() || player->getLoadState() != Player::POSTLOADED)
        return;

    if (!ActorProcessor::Process(*packet, baseActorList))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ActorPacket with identifier %i has arrived", packet->data[0]);

}

void Networking::processObjectPacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    if (!player->isHandshaked() || player->getLoadState() != Player::POSTLOADED)
        return;

    if (!ObjectProcessor::Process(*packet, baseObjectList))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled ObjectPacket with identifier %i has arrived", packet->data[0]);

}

void Networking::processWorldstatePacket(RakNet::Packet *packet)
{
    Player *player = Players::getPlayer(packet->guid);

    if (!player->isHandshaked() || player->getLoadState() != Player::POSTLOADED)
        return;

    if (!WorldstateProcessor::Process(*packet, baseWorldstate))
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled WorldstatePacket with identifier %i has arrived", packet->data[0]);

}

bool Networking::preInit(RakNet::Packet *packet, RakNet::BitStream &bsIn)
{
    if (packet->data[0] != ID_GAME_PREINIT)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "%s sent wrong first packet (ID_GAME_PREINIT was expected)",
                           packet->systemAddress.ToString());
        peer->CloseConnection(packet->systemAddress, true);
        return false;
    }

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Received ID_GAME_PREINIT from %s", packet->systemAddress.ToString());
    PacketPreInit::PluginContainer dataFiles;

    PacketPreInit packetPreInit(peer);
    packetPreInit.SetReadStream(&bsIn);
    packetPreInit.setChecksums(&dataFiles);
    packetPreInit.Read();

    if (!packetPreInit.isPacketValid() || dataFiles.empty()
        || std::any_of(dataFiles.begin(), dataFiles.end(), [](const auto& file) { return file.second.empty(); }))
    {
        LOG_APPEND(TimedLog::LOG_ERROR, "- Packet was invalid");
        peer->CloseConnection(packet->systemAddress, false); // close connection without notification
        return false;
    }

    auto dataFile = dataFiles.begin();
    if (samples.size() == dataFiles.size())
    {
        for (int i = 0; dataFile != dataFiles.end(); dataFile++, i++)
        {
            LOG_APPEND(TimedLog::LOG_INFO, "- idx: %i\tchecksum: %X\tfile: %s", i, dataFile->second[0], dataFile->first.c_str());
            // Check if the filenames match, ignoring case
            if (Misc::StringUtils::ciEqual(samples[i].first, dataFile->first))
            {
                auto &hashList = samples[i].second;
                // Proceed if no checksums have been listed for this dataFile on the server
                if (hashList.empty())
                    continue;
                auto it = find(hashList.begin(), hashList.end(), dataFile->second[0]);
                // Break the loop if the client's checksum isn't among those accepted by
                // the server
                if (it == hashList.end())
                    break;
            }
            else // name is incorrect
                break;
        }
    }
    RakNet::BitStream bs;
    packetPreInit.SetSendStream(&bs);

    // If the loop above was broken, then the client's data files do not match the server's
    if (dataFileEnforcementState && dataFile != dataFiles.end())
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Client was not allowed to connect due to incompatible data files");
        packetPreInit.setChecksums(&samples);
        packetPreInit.Send(packet->systemAddress);
        peer->CloseConnection(packet->systemAddress, true);
    }
    else
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- Client was allowed to connect");
        PacketPreInit::PluginContainer tmp;
        packetPreInit.setChecksums(&tmp);
        packetPreInit.setGUID(packet->guid);
        if (!packetPreInit.Send(packet->systemAddress))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "MT_PREINIT_RESPONSE_SEND_FAILED %s", packet->systemAddress.ToString());
            peer->CloseConnection(packet->systemAddress, true);
            return false;
        }
        Players::newPlayer(packet->guid); // create player if connection allowed
        // Route the request to the same authenticated transport address that sent pre-init.
        // A GUID lookup can resolve to the wrong interface on multi-adapter Windows hosts.
        RakNet::BitStream request;
        request.Write(static_cast<unsigned char>(ID_SYSTEM_HANDSHAKE));
        request.Write(packet->guid);
        if (!peer->Send(&request, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->systemAddress, false))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "MT_HANDSHAKE_REQUEST_SEND_FAILED %s", packet->systemAddress.ToString());
            peer->CloseConnection(packet->systemAddress, true);
            return false;
        }
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_HANDSHAKE_REQUEST_SENT %s", packet->systemAddress.ToString());
        return true;
    }

    return false;
}

void Networking::processPreviewSnapshot(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || packet->length > maxSnapshotBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{};
    RakNet::RakNetGUID claimed;
    PlayerSnapshot value;
    if (!input.Read(id) || id != ID_MT_PLAYER_SNAPSHOT || !input.Read(claimed)
        || claimed != packet->guid || !readSnapshot(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    auto existing = previewPlayers.find(packet->guid);
    const bool joined = existing == previewPlayers.end();
    if (!joined && (value.sequence <= existing->second.value.sequence
        || now - existing->second.received < std::chrono::milliseconds(40))) return;
    if (!joined && value.cell != existing->second.value.cell)
    {
        std::erase_if(previewNpcs, [&](const auto& entry) {
            return entry.first.first == packet->guid && !npcCellInScope(value.cell, entry.first.second);
        });
        std::erase_if(previewObjects, [&](const auto& entry) {
            if (entry.first.first != packet->guid || npcCellInScope(value.cell, entry.first.second)) return false;
            releaseObjectAuthority(entry.first.first, entry.first.second, entry.second.value.sequence);
            return true;
        });
        const auto dialogue = previewDialogues.find(packet->guid);
        if (dialogue != previewDialogues.end() && !npcCellInScope(value.cell, dialogue->second.value.values.cell))
            dialogue->second.received = {};
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_PLAYER_CELL_CHANGE");
    }
    // Only send preview state to other authenticated snapshot participants.
    if (joined)
    {
        // Do not replay a lease whose publisher has already lost presence.
        expireNpcAuthority(now);
        for (const auto& [guid, entry] : previewPlayers)
        {
            RakNet::BitStream out;
            if (writeSnapshot(out, guid, entry.value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        // Replay in sequence order so the client's per-publisher watermark is valid.
        std::vector<std::pair<RakNet::RakNetGUID, const ObjectEntry*>> replay;
        for (const auto& [key, entry] : previewObjects)
            if (objectLeaseFresh(entry.received, now)) replay.emplace_back(key.first, &entry);
        std::sort(replay.begin(), replay.end(), [](const auto& a, const auto& b) {
            return a.second->value.sequence < b.second->value.sequence;
        });
        for (const auto& [owner, entry] : replay)
        {
            RakNet::BitStream out;
            if (writeObjectBatch(out, owner, entry->value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        for (const auto& [key, entry] : previewNpcs)
        {
            RakNet::BitStream out;
            if (npcLeaseFresh(entry.received, now) && writeNpcBatch(out, key.first, entry.value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        for (const auto& [guid, entry] : previewDialogues)
        {
            const auto player = previewPlayers.find(guid);
            RakNet::BitStream out;
            if (entry.value.values.active && dialogueFresh(entry.received, now) && player != previewPlayers.end()
                && npcCellInScope(player->second.value.cell, entry.value.values.cell)
                && writeDialogueSession(out, guid, entry.value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        for (const auto& [guid, entry] : previewJournals)
        {
            const auto publisher = previewPlayers.find(guid);
            if (publisher == previewPlayers.end() || publisher->second.value.cell.kind == CellKind::Unavailable
                || !journalFresh(entry.received, now)) continue;
            RakNet::BitStream out;
            if (writeJournal(out, guid, entry.value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        sendQuestAuthority(packet->guid);
        sendSharedWorld(packet->guid);
        sendGlobals(packet->guid);
        for (const auto& [cell, progress] : cellProgress.cells) sendCellProgress(packet->guid, progress);
        for (const auto& [id, weather] : regionalWeather.states) sendRegionWeather(packet->guid, weather);
        for (const auto& [guid, entry] : previewInventories)
        {
            RakNet::BitStream out;
            if (writeInventory(out, guid, entry.value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        for (const auto& [guid, entry] : previewStatistics)
        {
            RakNet::BitStream out;
            if (writeStatistics(out, guid, entry.value))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        // Send the roster to the newcomer before any subsequent chat can arrive.
        for (const auto& [guid, entry] : previewPlayers)
        {
            const auto* unused = &entry;
            (void)unused;
            auto* participant = Players::getPlayer(guid);
            if (!participant) continue;
            RakNet::BitStream out;
            if (writePresence(out, guid, {participant->getId(), participant->previewName}))
                peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
        }
        RakNet::BitStream presence;
        if (writePresence(presence, packet->guid, {player->getId(), player->previewName}))
        {
            peer->Send(&presence, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false);
            for (const auto& [guid, entry] : previewPlayers)
                peer->Send(&presence, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
        }
        RakNet::BitStream fence;
        const WorldReplay replayFence{worldRecovered, sharedWorld.checkpoint.revision, sharedGlobals.checkpoint.revision,
            static_cast<std::uint16_t>(regionalWeather.states.size()), static_cast<std::uint16_t>(cellProgress.cells.size()),
            questAuthority.snapshot.revision};
        if (writeWorldReplay(fence, peer->GetMyGUID(), replayFence)
            && peer->Send(&fence, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false))
            pendingWorldReplay.insert_or_assign(packet->guid, replayFence);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_PLAYER_SNAPSHOT_JOIN %s", packet->systemAddress.ToString());
    }
    if (!joined && !authorityPresenceFresh(existing->second.value.cell, existing->second.received, now))
    {
        if (const auto journal = previewJournals.find(packet->guid); journal != previewJournals.end()) journal->second.received = {};
        if (const auto dialogue = previewDialogues.find(packet->guid); dialogue != previewDialogues.end()) dialogue->second.received = {};
        if (sharedWorld.release(packet->guid.g)) broadcastSharedWorld();
        regionalWeather.releaseOwner(packet->guid.g, {}, [this](const auto& weather) { broadcastRegionWeather(weather); });
        expireObjectAuthority(now);
        expireNpcAuthority(now);
    }
    const bool newVisit = joined || value.cell != existing->second.value.cell;
    previewPlayers.insert_or_assign(packet->guid, SnapshotEntry{value, now});
    if (newVisit)
        if (const auto* progress = cellProgress.visit(value.cell)) broadcastCellProgress(*progress);
    regionalWeather.releaseOwner(packet->guid.g, value.cell, [this](const auto& weather) { broadcastRegionWeather(weather); });
    if (value.cell.kind == CellKind::Unavailable)
    {
        if (sharedWorld.release(packet->guid.g)) broadcastSharedWorld();
        const auto journal = previewJournals.find(packet->guid);
        if (journal != previewJournals.end() && journal->second.received != std::chrono::steady_clock::time_point{})
        {
            journal->second.received = {};
            refreshQuestAuthority();
        }
        const auto dialogue = previewDialogues.find(packet->guid);
        if (dialogue != previewDialogues.end()) dialogue->second.received = {};
    }
    // Serialize the same snapshot once; keep reliable ordered delivery to each
    // authenticated participant, including players in different cells.
    if (previewPlayers.size() > 1)
    {
        RakNet::BitStream out;
        if (writeSnapshot(out, packet->guid, value))
            for (const auto& [guid, entry] : previewPlayers)
                if (guid != packet->guid)
                    peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    }
}

void Networking::processDialogueSession(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || packet->length > maxDialoguePacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{}; RakNet::RakNetGUID claimed; DialogueSession value;
    if (!input.Read(id) || id != ID_MT_DIALOGUE_SESSION || !input.Read(claimed)
        || claimed != packet->guid || !readDialogueSession(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    if (value.values.active && (!authorityParticipant(packet->guid, now)
        || !npcCellInScope(participant->second.value.cell, value.values.cell)))
    {
        value.values = {};
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_DIALOGUE_SCOPE_DENIED");
    }
    const auto old = previewDialogues.find(packet->guid);
    if (old != previewDialogues.end() && (value.revision <= old->second.value.revision
        || now - old->second.received < std::chrono::milliseconds(100))) return;
    // This loop runs on the server network thread. The first accepted opening
    // owns the reference until close, scope loss, disconnection or lease expiry.
    // Send a canonical inactive echo for a refused revision so the requester
    // can cancel before dispatching any native greeting or choice script.
    if (value.values.active)
    {
        for (const auto& [guid, entry] : previewDialogues)
        {
            if (guid == packet->guid || !sameDialogueReference(entry.value.values, value.values)
                || !dialogueFresh(entry.received, now) || !authorityParticipant(guid, now)
                || !npcCellInScope(previewPlayers.at(guid).value.cell, entry.value.values.cell)) continue;
            value.values = {};
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_DIALOGUE_BUSY");
            break;
        }
    }
    const bool changed = old == previewDialogues.end() || old->second.value.values != value.values;
    RakNet::BitStream out;
    if (!writeDialogueSession(out, packet->guid, value)) return;
    previewDialogues.insert_or_assign(packet->guid, DialogueEntry{value, now});
    for (const auto& [guid, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    if (changed) LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, value.values.active ? "MT_DIALOGUE_OPEN" : "MT_DIALOGUE_CLOSED");
}

void Networking::sendQuestAuthority(RakNet::RakNetGUID target)
{
    RakNet::BitStream out;
    if (writeQuestAuthority(out, peer->GetMyGUID(), questAuthority.snapshot))
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
}

void Networking::refreshQuestAuthority()
{
    std::map<RemotePlayerId, const PlayerJournal*> journals;
    const auto now = std::chrono::steady_clock::now();
    for (const auto& [guid, participant] : previewPlayers)
    {
        const auto entry = previewJournals.find(guid);
        const bool available = authorityParticipant(guid, now) && entry != previewJournals.end()
            && journalFresh(entry->second.received, now);
        journals.emplace(guid.g, available ? &entry->second.value : nullptr);
    }
    if (questAuthority.refresh(journals))
    {
        worldStorageDirty |= questAuthority.storageChanged;
        for (const auto& [guid, entry] : previewPlayers) sendQuestAuthority(guid);
    }
}

void Networking::processPreviewJournal(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || participant->second.value.cell.kind == CellKind::Unavailable || packet->length > maxJournalPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{}; RakNet::RakNetGUID claimed; PlayerJournal value;
    if (!input.Read(id) || id != ID_MT_PLAYER_JOURNAL || !input.Read(claimed)
        || claimed != packet->guid || !readJournal(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    const auto old = previewJournals.find(packet->guid);
    if (old != previewJournals.end() && (!journalRevisionAcceptable(old->second.value, value)
        || now - old->second.received < std::chrono::milliseconds(400))) return;
    const bool changed = old == previewJournals.end() || value.revision != old->second.value.revision;
    const bool renewed = old == previewJournals.end() || !journalFresh(old->second.received, now);
    RakNet::BitStream out;
    if (!writeJournal(out, packet->guid, value)) return;
    previewJournals.insert_or_assign(packet->guid, JournalEntry{value, now});
    for (const auto& [guid, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    if (changed || renewed) refreshQuestAuthority();
    if (changed) LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_JOURNAL_ACCEPTED");
}

void Networking::sendSharedWorld(RakNet::RakNetGUID target)
{
    RakNet::BitStream out;
    if (writeSharedWorld(out, peer->GetMyGUID(), sharedWorld.checkpoint))
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
}

void Networking::broadcastSharedWorld()
{
    worldStorageDirty = true;
    for (const auto& [guid, entry] : previewPlayers) sendSharedWorld(guid);
    if (sharedGlobals.reconcileOwner(sharedWorld.checkpoint.owner)) broadcastGlobals();
}

void Networking::sendRegionWeather(RakNet::RakNetGUID target, const RegionWeatherState& value)
{
    RakNet::BitStream out;
    if (writeRegionWeather(out, peer->GetMyGUID(), value))
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
}

void Networking::broadcastRegionWeather(const RegionWeatherState& value)
{
    worldStorageDirty = true;
    for (const auto& [guid, entry] : previewPlayers) sendRegionWeather(guid, value);
}

bool Networking::authorityParticipant(RakNet::RakNetGUID guid, std::chrono::steady_clock::time_point now) const
{
    const auto participant = previewPlayers.find(guid);
    return acknowledgedWorldReplay.contains(guid) && participant != previewPlayers.end()
        && authorityPresenceFresh(participant->second.value.cell, participant->second.received, now);
}

void Networking::processWorldReplayAck(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto expected = pendingWorldReplay.find(packet->guid);
    if (!player || !player->isHandshaked() || !previewPlayers.contains(packet->guid)
        || expected == pendingWorldReplay.end() || packet->length > maxWorldReplayPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{}; RakNet::RakNetGUID claimed; WorldReplay ack;
    if (!input.Read(id) || id != ID_MT_WORLD_REPLAY_ACK || !input.Read(claimed)
        || claimed != packet->guid || !readWorldReplay(input, ack) || ack != expected->second) return;
    acknowledgedWorldReplay.insert(packet->guid);
    pendingWorldReplay.erase(expected);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_WORLD_REPLAY_ACK_OK");
}

void Networking::reportAuthorityConflict(RakNet::RakNetGUID guid, const char* reason)
{
    const auto now = std::chrono::steady_clock::now();
    const auto previous = authorityConflictAt.find(guid);
    if (previous != authorityConflictAt.end() && now - previous->second < std::chrono::seconds(2)) return;
    authorityConflictAt.insert_or_assign(guid, now);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_WORLD_AUTHORITY_DENIED %s", reason);
}

void Networking::reconcileWorldAuthority(std::chrono::steady_clock::time_point now)
{
    // Do not elect a different owner merely because a peer is connected: it must
    // submit a compatible proposal after its own replay acknowledgement.
    for (const auto& [guid, participant] : previewPlayers)
    {
        if (authorityParticipant(guid, now)) continue;
        // A stale presence must not resurrect previously cached observations when it returns.
        if (const auto journal = previewJournals.find(guid); journal != previewJournals.end()) journal->second.received = {};
        if (const auto dialogue = previewDialogues.find(guid); dialogue != previewDialogues.end()) dialogue->second.received = {};
        if (sharedWorld.release(guid.g)) broadcastSharedWorld();
        regionalWeather.releaseOwner(guid.g, {}, [this](const auto& weather) { broadcastRegionWeather(weather); });
    }
    expireNpcAuthority(now);
    expireObjectAuthority(now);
    refreshQuestAuthority();
}

void Networking::processRegionWeather(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || packet->length > maxRegionWeatherPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{}; RakNet::RakNetGUID claimed; RegionWeatherProposal value;
    if (!input.Read(id) || id != ID_MT_REGION_WEATHER_PROPOSAL || !input.Read(claimed)
        || claimed != packet->guid || !readRegionWeather(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    const auto notify = [this](const auto& weather) { broadcastRegionWeather(weather); };
    regionalWeather.expire(now, notify);
    const auto watermark = weatherSequences.find(packet->guid);
    if (watermark != weatherSequences.end() && value.sequence <= watermark->second) return;
    if (regionalWeather.accept(packet->guid.g, value, participant->second.value.cell, now, notify))
        weatherSequences.insert_or_assign(packet->guid, value.sequence);
    else reportAuthorityConflict(packet->guid, "regional-weather");
}

void Networking::sendCellProgress(RakNet::RakNetGUID target, const CellProgress& value)
{
    RakNet::BitStream out;
    if (writeCellProgress(out, peer->GetMyGUID(), value))
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
}

void Networking::broadcastCellProgress(const CellProgress& value)
{
    worldStorageDirty = true;
    RakNet::BitStream out;
    if (!writeCellProgress(out, peer->GetMyGUID(), value)) return;
    for (const auto& [guid, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
}

void Networking::sendGlobals(RakNet::RakNetGUID target)
{
    RakNet::BitStream out;
    if (writeGlobals(out, peer->GetMyGUID(), sharedGlobals.checkpoint))
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
}

void Networking::broadcastGlobals()
{
    worldStorageDirty = true;
    for (const auto& [guid, entry] : previewPlayers) sendGlobals(guid);
}

void Networking::processGlobalProposal(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || participant->second.value.cell.kind == CellKind::Unavailable || packet->length > maxGlobalPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{}; RakNet::RakNetGUID claimed; GlobalProposal value;
    if (!input.Read(id) || id != ID_MT_GLOBAL_PROPOSAL || !input.Read(claimed)
        || claimed != packet->guid || !readGlobals(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    if (sharedWorld.expire(now)) broadcastSharedWorld();
    const auto owner = sharedWorld.checkpoint.owner;
    if (packet->guid.g != owner) { reportAuthorityConflict(packet->guid, "global-owner"); return; }
    const auto revision = sharedGlobals.checkpoint.revision;
    if (sharedGlobals.accept(packet->guid.g, owner, value, now) && sharedGlobals.checkpoint.revision != revision)
        broadcastGlobals();
    else if (value.baseRevision != sharedGlobals.checkpoint.revision)
        sendGlobals(packet->guid);
}

void Networking::processWorldProposal(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || participant->second.value.cell.kind == CellKind::Unavailable || packet->length > maxWorldPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{}; RakNet::RakNetGUID claimed; WorldProposal value;
    if (!input.Read(id) || id != ID_MT_WORLD_PROPOSAL || !input.Read(claimed)
        || claimed != packet->guid || !readWorldProposal(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    if (sharedWorld.expire(now)) broadcastSharedWorld();
    const auto watermark = worldSequences.find(packet->guid);
    if (watermark != worldSequences.end() && value.sequence <= watermark->second) return;
    if (sharedWorld.checkpoint.revision && !sharedWorld.checkpoint.owner
        && !recoveredClockCompatible(sharedWorld.checkpoint, value.values))
    {
        reportAuthorityConflict(packet->guid, "clock-checkpoint");
        return;
    }
    const auto revision = sharedWorld.checkpoint.revision;
    if (sharedWorld.accept(packet->guid.g, value, now))
    {
        worldSequences.insert_or_assign(packet->guid, value.sequence);
        if (sharedWorld.checkpoint.revision != revision) broadcastSharedWorld();
    }
    else reportAuthorityConflict(packet->guid, "clock-proposal");
}

void Networking::processPreviewInventory(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || !previewPlayers.contains(packet->guid)
        || packet->length > maxInventoryPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{};
    RakNet::RakNetGUID claimed;
    PlayerInventory value;
    if (!input.Read(id) || id != ID_MT_PLAYER_INVENTORY || !input.Read(claimed)
        || claimed != packet->guid || !readInventory(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    const auto existing = previewInventories.find(packet->guid);
    if (existing != previewInventories.end())
    {
        if (value.revision <= existing->second.value.revision
            || now - existing->second.received < std::chrono::milliseconds(100)) return;
    }
    // Complete replacement makes repeated counts idempotent rather than additive.
    previewInventories.insert_or_assign(packet->guid, InventoryEntry{value, now});
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_INVENTORY_ACCEPTED revision=%u entries=%u",
        static_cast<unsigned>(value.revision), static_cast<unsigned>(value.items.size()));
    // Echo the accepted state to its sender as an acknowledgement, and to participants.
    for (const auto& [guid, entry] : previewPlayers)
    {
        RakNet::BitStream out;
        if (writeInventory(out, packet->guid, value))
            peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    }
}

void Networking::processPreviewStatistics(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || !previewPlayers.contains(packet->guid)
        || packet->length > maxStatisticsPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{};
    RakNet::RakNetGUID claimed;
    PlayerStatistics value;
    if (!input.Read(id) || id != ID_MT_PLAYER_STATISTICS || !input.Read(claimed)
        || claimed != packet->guid || !readStatistics(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    const auto existing = previewStatistics.find(packet->guid);
    if (existing != previewStatistics.end()
        && (value.revision <= existing->second.value.revision
            || now - existing->second.received < std::chrono::milliseconds(100))) return;
    previewStatistics.insert_or_assign(packet->guid, StatisticsEntry{value, now});
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_STATISTICS_ACCEPTED revision=%u",
        static_cast<unsigned>(value.revision));
    for (const auto& [guid, entry] : previewPlayers)
    {
        RakNet::BitStream out;
        if (writeStatistics(out, packet->guid, value))
            peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    }
}

void Networking::processPreviewChat(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || !previewPlayers.contains(packet->guid)
        || packet->length > maxInteractionPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{};
    RakNet::RakNetGUID claimed;
    PlayerChat value;
    if (!input.Read(id) || id != ID_MT_PLAYER_CHAT || !input.Read(claimed)
        || claimed != packet->guid || !readChat(input, value)) return;
    const auto now = std::chrono::steady_clock::now();
    const auto existing = previewChat.find(packet->guid);
    if (existing != previewChat.end()
        && (value.sequence <= existing->second.sequence
            || now - existing->second.received < std::chrono::milliseconds(750))) return;
    previewChat.insert_or_assign(packet->guid, ChatEntry{value.sequence, now});
    RakNet::BitStream out;
    if (!writeChat(out, packet->guid, value)) return;
    for (const auto& [guid, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    // Never log chat contents.
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_CHAT_ACCEPTED");
}

void Networking::expireNpcAuthority(std::chrono::steady_clock::time_point now)
{
    std::erase_if(npcCombatHandoffs, [&](const auto& entry) {
        const auto& transfer = entry.second;
        if (transfer.confirmed)
        {
            const auto current = previewNpcs.find({transfer.owner, entry.first});
            return now - transfer.received >= std::chrono::seconds(3)
                || current == previewNpcs.end() || !npcLeaseFresh(current->second.received, now)
                || !authorityParticipant(transfer.owner, now)
                || !npcCellInScope(previewPlayers.at(transfer.owner).value.cell, entry.first);
        }
        const auto publisher = RakNet::RakNetGUID(transfer.claim.previousOwner);
        const auto canonical = previewNpcs.find(std::make_pair(publisher, entry.first));
        return now - transfer.received >= npcAuthorityTimeout || canonical == previewNpcs.end()
            || !npcLeaseFresh(canonical->second.received, now) || !authorityParticipant(publisher, now)
            || !npcCellInScope(previewPlayers.at(publisher).value.cell, entry.first)
            || !authorityParticipant(transfer.owner, now)
            || previewPlayers.at(transfer.owner).value.cell != entry.first;
    });
    for (auto it = previewNpcs.begin(); it != previewNpcs.end();)
    {
        if (!npcLeaseFresh(it->second.received, now) || !authorityParticipant(it->first.first, now)
            || !npcCellInScope(previewPlayers.at(it->first.first).value.cell, it->first.second))
        {
            it = previewNpcs.erase(it);
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_NPC_AUTHORITY_EXPIRED");
        }
        else ++it;
    }
}

void Networking::processNpcSnapshot(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || packet->length > maxNpcPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char id{};
    RakNet::RakNetGUID claimed;
    NpcBatch value;
    if (!input.Read(id) || id != ID_MT_NPC_SNAPSHOT || !input.Read(claimed)
        || claimed != packet->guid || !readNpcBatch(input, value) || !npcCellInScope(participant->second.value.cell, value.cell)) return;
    // First valid publisher owns the cell while renewing its lease.
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    expireNpcAuthority(now);
    for (const auto& [key, entry] : previewNpcs)
        if (key.first != packet->guid && entry.value.cell == value.cell)
        {
            // Competing publishers may retry every 100ms for multiple cells.
            // Keep the diagnostic, but never flood synchronous server logs.
            const auto previous = npcConflictAt.find(packet->guid);
            if (previous == npcConflictAt.end() || now - previous->second >= std::chrono::seconds(2))
            {
                npcConflictAt.insert_or_assign(packet->guid, now);
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_NPC_AUTHORITY_CONFLICT");
            }
            return;
        }
    const auto watermark = previewNpcSequences.find(packet->guid);
    if (watermark != previewNpcSequences.end() && value.sequence <= watermark->second) return;
    const auto key = std::make_pair(packet->guid, value.cell);
    const auto old = previewNpcs.find(key);
    if (old != previewNpcs.end() && (value.sequence <= old->second.value.sequence
        || now - old->second.received < npcServerMinInterval)) return;
    // RC2.5 observes the publisher's actual native local-player target.
    // Never treat a claimed GUID as permission to target a different peer.
    const auto stats = previewStatistics.find(packet->guid);
    const bool dead = stats != previewStatistics.end() && stats->second.value.values.dead;
    for (auto& actor : value.actors)
        if (!observedNpcTargetAllowed(packet->guid.g, actor.targetPlayer, true,
            npcCellInScope(value.cell, participant->second.value.cell), dead))
            actor.targetPlayer = 0;
    const bool acquired = old == previewNpcs.end();
    RakNet::BitStream out;
    if (!writeNpcBatch(out, packet->guid, value)) return;
    const auto offer = npcCombatHandoffs.find(value.cell);
    if (offer != npcCombatHandoffs.end() && !offer->second.confirmed
        && (!sameHandoffRoster(offer->second.offered, value)
            || !eligibleCombatHandoff(value, offer->second.claim, previewPlayers.at(offer->second.owner).value)))
        npcCombatHandoffs.erase(offer);
    previewNpcSequences.insert_or_assign(packet->guid, value.sequence);
    previewNpcs.insert_or_assign(key, NpcEntry{std::move(value), now});
    if (acquired) LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_NPC_AUTHORITY_ACQUIRED");
    for (const auto& [guid, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
}

void Networking::processNpcCombatRequest(RakNet::Packet* packet)
{
    const auto now = std::chrono::steady_clock::now();
    const auto participant = previewPlayers.find(packet->guid);
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || !authorityParticipant(packet->guid, now) || packet->length > maxNpcCombatClaimBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char type{}; RakNet::RakNetGUID claimed;
    NpcCombatClaim claim; std::uint32_t seedMarker{}; CombatMessage mode{};
    if (!input.Read(type) || type != ID_MT_NPC_COMBAT || !input.Read(claimed)
        || claimed != packet->guid || !readCombatMessage(input, mode) || mode != CombatMessage::Request
        || !readNpcCombatClaim(input, claim, seedMarker) || seedMarker
        || claim.previousOwner == packet->guid.g || claim.cell != participant->second.value.cell) return;
    const auto previous = npcCombatRequests.find(packet->guid);
    if (previous != npcCombatRequests.end() && (claim.sequence <= previous->second.first
        || now - previous->second.second < std::chrono::milliseconds(500))) return;
    npcCombatRequests.insert_or_assign(packet->guid, std::make_pair(claim.sequence, now));
    expireNpcAuthority(now);
    if (npcCombatHandoffs.contains(claim.cell)) return;
    auto old = std::find_if(previewNpcs.begin(), previewNpcs.end(), [&](const auto& entry) {
        return entry.first.first.g == claim.previousOwner && entry.first.second == claim.cell;
    });
    const auto stats = previewStatistics.find(packet->guid);
    if (stats == previewStatistics.end() || stats->second.value.values.dead) return;
    if (old == previewNpcs.end() || !eligibleCombatHandoff(old->second.value, claim, participant->second.value))
        return;
    // Phase one is private. The old publisher continues sending, even if
    // the requester disconnects or cannot bind all native actors.
    const auto& offered = old->second.value;
    RakNet::BitStream grant;
    if (!writeNpcCombatClaim(grant, peer->GetMyGUID(), claim, offered.sequence)
        || !peer->Send(&grant, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false)) return;
    npcCombatHandoffs.insert_or_assign(claim.cell, CombatHandoff{packet->guid, claim, offered, now, false});
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_NPC_COMBAT_HANDOFF_OFFERED");
}

void Networking::processNpcCombatAck(RakNet::Packet* packet)
{
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now) || packet->length > maxNpcCombatClaimBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char type{}; RakNet::RakNetGUID claimed;
    NpcCombatClaim claim; std::uint32_t seed{}; CombatMessage mode{};
    if (!input.Read(type) || type != ID_MT_NPC_COMBAT || !input.Read(claimed)
        || claimed != packet->guid || !readCombatMessage(input, mode) || mode != CombatMessage::Ack
        || !readNpcCombatClaim(input, claim, seed) || !seed) return;
    expireNpcAuthority(now);
    const auto transfer = npcCombatHandoffs.find(claim.cell);
    if (transfer == npcCombatHandoffs.end() || transfer->second.confirmed
        || transfer->second.owner != packet->guid || transfer->second.claim != claim
        || transfer->second.offered.sequence != seed) return;
    const auto canonical = previewNpcs.find({RakNet::RakNetGUID(claim.previousOwner), claim.cell});
    const auto stats = previewStatistics.find(packet->guid);
    if (canonical == previewNpcs.end() || canonical->second.value.sequence < seed
        || !sameHandoffRoster(transfer->second.offered, canonical->second.value)
        || !eligibleCombatHandoff(canonical->second.value, claim, previewPlayers.at(packet->guid).value)
        || stats == previewStatistics.end() || stats->second.value.values.dead) return;

    // Phase two uses the newest canonical state, never the older offer or a
    // transform provided by the claimant. Use the claimant's sequence space.
    const auto watermark = previewNpcSequences.find(packet->guid);
    const auto last = watermark == previewNpcSequences.end() ? 0u : watermark->second;
    if (last == std::numeric_limits<std::uint32_t>::max()) return;
    NpcBatch current = canonical->second.value;
    current.sequence = last + 1;
    RakNet::BitStream snapshot, confirmation;
    if (!writeNpcBatch(snapshot, packet->guid, current)
        || !writeNpcCombatClaim(confirmation, peer->GetMyGUID(), claim, current.sequence, true)) return;
    if (!peer->Send(&snapshot, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false)
        || !peer->Send(&confirmation, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, packet->guid, false)) return;
    previewNpcs.erase(canonical);
    previewNpcSequences.insert_or_assign(packet->guid, current.sequence);
    previewNpcs.insert_or_assign(std::make_pair(packet->guid, claim.cell), NpcEntry{std::move(current), now});
    transfer->second.confirmed = true;
    transfer->second.received = now;
    for (const auto& [guid, entry] : previewPlayers)
        if (guid != packet->guid)
            peer->Send(&snapshot, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_NPC_COMBAT_HANDOFF_CONFIRMED");
}

void Networking::releaseObjectAuthority(RakNet::RakNetGUID owner, const PlayerCell& cell, std::uint32_t sequence)
{
    RakNet::BitStream out;
    if (!writeObjectRelease(out, owner, cell, sequence)) return;
    for (const auto& [target, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_OBJECT_AUTHORITY_RELEASED");
}

void Networking::expireObjectAuthority(std::chrono::steady_clock::time_point now)
{
    std::erase_if(previewObjects, [&](const auto& entry) {
        if (objectLeaseFresh(entry.second.received, now) && authorityParticipant(entry.first.first, now)) return false;
        releaseObjectAuthority(entry.first.first, entry.first.second, entry.second.value.sequence);
        return true;
    });
}

void Networking::processObjectSnapshot(RakNet::Packet* packet)
{
    auto* player = Players::getPlayer(packet->guid);
    const auto participant = previewPlayers.find(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || packet->length > maxObjectPacketBytes) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char type{};
    RakNet::RakNetGUID claimed;
    ObjectBatch value;
    if (!input.Read(type) || type != ID_MT_OBJECT_SNAPSHOT || !input.Read(claimed)
        || claimed != packet->guid || !readObjectBatch(input, value) || value.interaction != WorldInteraction::None
        || !npcCellInScope(participant->second.value.cell, value.cell)
        || std::any_of(value.objects.begin(), value.objects.end(), [](const auto& object) {
            return object.contentFile == sharedDropFile; })) return;
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    expireObjectAuthority(now);
    for (const auto& [key, entry] : previewObjects)
        if (key.first != packet->guid && key.second == value.cell)
        {
            const auto previous = objectConflictAt.find(packet->guid);
            if (previous == objectConflictAt.end() || now - previous->second >= std::chrono::seconds(2))
            {
                objectConflictAt.insert_or_assign(packet->guid, now);
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_OBJECT_AUTHORITY_CONFLICT");
            }
            return;
        }
    const auto watermark = previewObjectSequences.find(packet->guid);
    if (watermark != previewObjectSequences.end() && value.sequence <= watermark->second) return;
    const auto key = std::make_pair(packet->guid, value.cell);
    const auto old = previewObjects.find(key);
    const bool acquiring = old == previewObjects.end();
    if (!acquiring && now - old->second.received < std::chrono::milliseconds(400)) return;
    if (!acquiring)
    {
        const auto pinned = transferredContainers.find(value.cell);
        const auto progress = cellProgress.cells.find(value.cell);
        if (progress != cellProgress.cells.end())
        {
            if (pinned != transferredContainers.end()) reconcileContainerPayloads(value, progress->second, &pinned->second);
            reconcileGroundCounts(value, progress->second);
        }
    }
    if (acquiring && recoveredCells.contains(value.cell))
    {
        const auto progress = cellProgress.cells.find(value.cell);
        if (progress == cellProgress.cells.end() || !recoveredCellCompatible(progress->second, value))
        {
            reportAuthorityConflict(packet->guid, "restored-cell");
            return;
        }
    }
    if (acquiring)
    {
        const auto progress = cellProgress.cells.find(value.cell);
        if (progress != cellProgress.cells.end() && !liveCellAcquisitionCompatible(progress->second, value))
        {
            reportAuthorityConflict(packet->guid, "live-cell-items");
            return;
        }
    }
    RakNet::BitStream out;
    if (!writeObjectBatch(out, packet->guid, value)) return;
    const bool changed = acquiring || old->second.value.complete != value.complete
        || old->second.value.objects != value.objects;
    previewObjectSequences.insert_or_assign(packet->guid, value.sequence);
    if (changed)
        if (const auto* progress = cellProgress.observe(value)) broadcastCellProgress(*progress);
    previewObjects.insert_or_assign(key, ObjectEntry{std::move(value), now});
    for (const auto& [guid, entry] : previewPlayers)
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    if (acquiring) LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_OBJECT_AUTHORITY_ACQUIRED");
    if (changed) LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_OBJECT_SNAPSHOT_ACCEPTED");
}

bool Networking::commitContainerTransfer(const ContainerTransfer& request, RakNet::RakNetGUID sender,
    std::chrono::steady_clock::time_point now)
{
    const auto participant = previewPlayers.find(sender);
    const auto inventory = previewInventories.find(sender);
    const auto cell = cellProgress.cells.find(request.cell);
    if (participant == previewPlayers.end() || participant->second.value.cell != request.cell
        || inventory == previewInventories.end() || cell == cellProgress.cells.end()) return false;
    expireObjectAuthority(now);
    const auto owner = std::find_if(previewObjects.begin(), previewObjects.end(),
        [&](const auto& entry) { return entry.first.second == request.cell; });
    if (owner == previewObjects.end()) return false;
    if (request.op == ContainerOp::GroundTake || request.op == ContainerOp::GroundDrop)
    {
        auto position = request.dropPosition;
        if (request.op == ContainerOp::GroundTake)
        {
            if (!cell->second.archive) return false;
            const auto* ground = findGroundStack(request.key.first == sharedDropFile ? *cell->second.archive : owner->second.value,
                request.key, request.base);
            if (!ground || !ground->count) return false;
            position = ground->position;
        }
        float distanceSquared = 0.f;
        for (unsigned i = 0; i < 3; ++i)
        {
            const float delta = participant->second.value.position[i] - position[i];
            distanceSquared += delta * delta;
        }
        if (!std::isfinite(distanceSquared) || distanceSquared > 512.f * 512.f) return false;
        const auto stats = previewStatistics.find(sender);
        if (stats != previewStatistics.end() && stats->second.value.values.dead) return false;
    }
    auto plan = planTransfer(request, cell->second, owner->second.value, inventory->second.value);
    if (!plan) return false;
    auto staged = cell->second;
    auto live = owner->second.value;
    RakNet::BitStream progressPacket, inventoryPacket;
    if (!stageTransfer(request, *plan, staged, live)
        || !writeCellProgress(progressPacket, peer->GetMyGUID(), staged)
        || !writeInventory(inventoryPacket, sender, plan->inventory)) return false;

    // Networking runs on one thread. Never acknowledge a change until the configured
    // world save has been replaced successfully. Leave lease times and owner sequences alone.
    const bool dirty = worldStorageDirty;
    const auto key = receiptKey(request);
    if (!transferReceipts.emplace(key, TransferReceipt{request, TransferStatus::Accepted, now}).second) return false;
    std::swap(cell->second, staged);
    worldStorageDirty = true;
    if (!flushWorldStorage())
    {
        std::swap(cell->second, staged);
        transferReceipts.erase(key);
        worldStorageDirty = dirty;
        return false;
    }
    if (request.op != ContainerOp::GroundTake && request.op != ContainerOp::GroundDrop)
        transferredContainers[request.cell].insert(request.key);
    owner->second.value = std::move(live);
    inventory->second = InventoryEntry{std::move(plan->inventory), now};
    for (const auto& [guid, entry] : previewPlayers)
    {
        peer->Send(&progressPacket, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
        peer->Send(&inventoryPacket, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, guid, false);
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_CONTAINER_TRANSFER_COMMITTED sequence=%u", request.sequence);
    if (request.op == ContainerOp::GroundTake)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_GROUND_TAKE_COMMITTED sequence=%u", request.sequence);
    if (request.op == ContainerOp::GroundDrop)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_GROUND_DROP_COMMITTED sequence=%u", request.sequence);
    return true;
}

void Networking::processContainerTransfer(RakNet::Packet* packet)
{
    const auto now = std::chrono::steady_clock::now();
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || packet->length > maxTransferPacketBytes
        || !authorityParticipant(packet->guid, now)) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char type{};
    RakNet::RakNetGUID claimed;
    ContainerTransfer request;
    TransferStatus mode{};
    if (!input.Read(type) || type != ID_MT_CONTAINER_TRANSFER || !input.Read(claimed)
        || claimed != packet->guid || !readTransfer(input, mode, request)
        || (mode != TransferStatus::Request && mode != TransferStatus::Query)
        || (mode == TransferStatus::Request && request.origin != claimed.g)) return;

    // Exact historical keys survive later operations and persistent restarts.
    // Unknown or reused sequence numbers never submit a historical debit again.
    const auto key = receiptKey(request);
    const auto old = transferReceipts.find(key);
    TransferStatus result = TransferStatus::Unknown;
    if (old != transferReceipts.end())
        result = lookupTransfer(old->second, request);
    else if (mode == TransferStatus::Request && newerTransferSequence(transferReceipts, request))
    {
        if (transferReceipts.size() < maxTransferReceipts)
        {
            result = commitContainerTransfer(request, claimed, now) ? TransferStatus::Accepted : TransferStatus::Conflict;
            if (result == TransferStatus::Conflict)
            {
                const bool dirty = worldStorageDirty;
                transferReceipts.emplace(key, TransferReceipt{request, result, now});
                worldStorageDirty = true;
                // A definitive rejection must also survive a persistent restart.
                if (!flushWorldStorage())
                {
                    transferReceipts.erase(key);
                    worldStorageDirty = dirty;
                    result = TransferStatus::Unknown;
                }
            }
        }
        else
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "MT_TRANSFER_HISTORY_FULL; preserve world archive; new transfers refused");
    }
    RakNet::BitStream out;
    if (writeTransfer(out, peer->GetMyGUID(), result, request))
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, claimed, false);
}

void Networking::processDoorRequest(RakNet::Packet* packet)
{
    const auto participant = previewPlayers.find(packet->guid);
    auto* player = Players::getPlayer(packet->guid);
    if (!player || !player->isHandshaked() || participant == previewPlayers.end()
        || packet->length > 1024) return;
    RakNet::BitStream input(packet->data, packet->length, false);
    unsigned char type{};
    RakNet::RakNetGUID claimed;
    ObjectBatch request;
    if (!input.Read(type) || type != ID_MT_DOOR_REQUEST || !input.Read(claimed)
        || claimed != packet->guid || !readObjectBatch(input, request) || !validObjectRequest(request)
        || participant->second.value.cell != request.cell) return;
    const auto now = std::chrono::steady_clock::now();
    if (!authorityParticipant(packet->guid, now)) return;
    const auto stats = previewStatistics.find(packet->guid);
    if (stats != previewStatistics.end() && stats->second.value.values.dead) return;
    const auto previous = doorRequests.find(packet->guid);
    if (previous != doorRequests.end() && (request.sequence <= previous->second.first
        || now - previous->second.second < std::chrono::milliseconds(250))) return;
    doorRequests.insert_or_assign(packet->guid, std::make_pair(request.sequence, now));
    expireObjectAuthority(now);
    for (const auto& [key, entry] : previewObjects)
    {
        if (key.first == packet->guid || key.second != request.cell) continue;
        const auto& wanted = request.objects.front();
        const auto match = std::find_if(entry.value.objects.begin(), entry.value.objects.end(),
            [&](const auto& door) { return request.interaction == WorldInteraction::None
                ? sameRequestedDoor(door, wanted) : sameInteractionTarget(door, wanted, request.interaction); });
        if (match == entry.value.objects.end()) return;
        float distanceSquared = 0.f;
        for (unsigned i = 0; i < 3; ++i)
        {
            const float delta = participant->second.value.position[i] - match->position[i];
            distanceSquared += delta * delta;
        }
        if (!std::isfinite(distanceSquared) || distanceSquared > 512.f * 512.f) return;
        // Forward only the requested intent and the authority's known identity.
        auto approved = *match;
        if (request.interaction == WorldInteraction::None) approved.door.motion = wanted.door.motion;
        else approved.container = {};
        request.objects = {approved};
        RakNet::BitStream out;
        if (writeObjectBatch(out, packet->guid, request, 1024, ID_MT_DOOR_REQUEST))
            peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, key.first, false);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_DOOR_REQUEST_ROUTED");
        return;
    }
}

void Networking::removePreviewSnapshot(RakNet::RakNetGUID guid)
{
    std::erase_if(previewNpcs, [&](const auto& entry) { return entry.first.first == guid; });
    pendingWorldReplay.erase(guid);
    acknowledgedWorldReplay.erase(guid);
    worldSequences.erase(guid);
    weatherSequences.erase(guid);
    authorityConflictAt.erase(guid);
    previewNpcSequences.erase(guid);
    npcCombatRequests.erase(guid);
    std::erase_if(npcCombatHandoffs, [&](const auto& entry) {
        return entry.second.owner == guid || (!entry.second.confirmed && entry.second.claim.previousOwner == guid.g);
    });
    npcConflictAt.erase(guid);
    objectConflictAt.erase(guid);
    std::erase_if(previewObjects, [&](const auto& entry) {
        if (entry.first.first != guid) return false;
        releaseObjectAuthority(guid, entry.first.second, entry.second.value.sequence);
        return true;
    });
    previewObjectSequences.erase(guid);
    doorRequests.erase(guid);
    previewChat.erase(guid);
    previewStatistics.erase(guid);
    previewInventories.erase(guid);
    previewJournals.erase(guid);
    previewDialogues.erase(guid);
    if (!previewPlayers.erase(guid)) return;
    for (const auto& [target, entry] : previewPlayers)
    {
        RakNet::BitStream out;
        out.Write(static_cast<unsigned char>(ID_MT_PLAYER_LEAVE));
        out.Write(guid);
        peer->Send(&out, HIGH_PRIORITY, RELIABLE_ORDERED, CHANNEL_SYSTEM, target, false);
    }
    refreshQuestAuthority();
    if (sharedWorld.release(guid.g)) broadcastSharedWorld();
    regionalWeather.releaseOwner(guid.g, {}, [this](const auto& weather) { broadcastRegionWeather(weather); });
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_PLAYER_SNAPSHOT_LEAVE");
}

void Networking::update(RakNet::Packet *packet, RakNet::BitStream &bsIn)
{
    if (packet->data[0] == ID_MT_PLAYER_SNAPSHOT)
        processPreviewSnapshot(packet);
    else if (packet->data[0] == ID_MT_WORLD_REPLAY_ACK)
        processWorldReplayAck(packet);
    else if (packet->data[0] == ID_MT_DIALOGUE_SESSION)
        processDialogueSession(packet);
    else if (packet->data[0] == ID_MT_REGION_WEATHER_PROPOSAL)
        processRegionWeather(packet);
    else if (packet->data[0] == ID_MT_GLOBAL_PROPOSAL)
        processGlobalProposal(packet);
    else if (packet->data[0] == ID_MT_WORLD_PROPOSAL)
        processWorldProposal(packet);
    else if (packet->data[0] == ID_MT_PLAYER_JOURNAL)
        processPreviewJournal(packet);
    else if (packet->data[0] == ID_MT_PLAYER_INVENTORY)
        processPreviewInventory(packet);
    else if (packet->data[0] == ID_MT_PLAYER_STATISTICS)
        processPreviewStatistics(packet);
    else if (packet->data[0] == ID_MT_PLAYER_CHAT)
        processPreviewChat(packet);
    else if (packet->data[0] == ID_MT_NPC_SNAPSHOT)
        processNpcSnapshot(packet);
    else if (packet->data[0] == ID_MT_NPC_COMBAT)
    {
        if (packet->length > maxNpcCombatClaimBytes) return;
        RakNet::BitStream input(packet->data, packet->length, false);
        unsigned char type{}; RakNet::RakNetGUID claimed; CombatMessage mode{};
        if (!input.Read(type) || !input.Read(claimed) || claimed != packet->guid
            || !readCombatMessage(input, mode)) return;
        if (mode == CombatMessage::Request) processNpcCombatRequest(packet);
        else if (mode == CombatMessage::Ack) processNpcCombatAck(packet);
        // Grant is server-only.
    }
    else if (packet->data[0] == ID_MT_OBJECT_SNAPSHOT)
        processObjectSnapshot(packet);
    else if (packet->data[0] == ID_MT_CONTAINER_TRANSFER)
        processContainerTransfer(packet);
    else if (packet->data[0] == ID_MT_DOOR_REQUEST)
        processDoorRequest(packet);
    else if (packet->data[0] == ID_MT_PLAYER_LEAVE || packet->data[0] == ID_MT_PLAYER_PRESENCE
        || packet->data[0] == ID_MT_OBJECT_RELEASE || packet->data[0] == ID_MT_QUEST_AUTHORITY || packet->data[0] == ID_MT_WORLD_STATE || packet->data[0] == ID_MT_REGION_WEATHER_STATE || packet->data[0] == ID_MT_GLOBAL_STATE || packet->data[0] == ID_MT_CELL_PROGRESS || packet->data[0] == ID_MT_WORLD_REPLAY)
        return; // Only the server can announce presence and departure.
    else if (systemPacketController->ContainsPacket(packet->data[0]))
    {
        systemPacketController->SetStream(&bsIn, nullptr);
        processSystemPacket(packet);
    }
    else if (playerPacketController->ContainsPacket(packet->data[0]))
    {
        playerPacketController->SetStream(&bsIn, nullptr);
        processPlayerPacket(packet);
    }
    else if (actorPacketController->ContainsPacket(packet->data[0]))
    {
        actorPacketController->SetStream(&bsIn, 0);
        processActorPacket(packet);
    }
    else if (objectPacketController->ContainsPacket(packet->data[0]))
    {
        objectPacketController->SetStream(&bsIn, 0);
        processObjectPacket(packet);
    }
    else if (worldstatePacketController->ContainsPacket(packet->data[0]))
    {
        worldstatePacketController->SetStream(&bsIn, 0);
        processWorldstatePacket(packet);
    }
    else
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Unhandled RakNet packet with identifier %i has arrived", packet->data[0]);
}

void Networking::newPlayer(RakNet::RakNetGUID guid)
{
    playerPacketController->GetPacket(ID_PLAYER_BASEINFO)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_STATS_DYNAMIC)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_POSITION)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_CELL_CHANGE)->RequestData(guid);
    playerPacketController->GetPacket(ID_PLAYER_EQUIPMENT)->RequestData(guid);

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Sending info about other players to %lu", guid.g);

    for (TPlayers::iterator pl = players->begin(); pl != players->end(); pl++) //sending other players to new player
    {
        // If we are iterating over the new player, don't send the packets below
        if (pl->first == guid) continue;

        // If an invalid key makes it into the Players map, ignore it
        else if (pl->first == RakNet::UNASSIGNED_CRABNET_GUID) continue;

        // if player not fully connected
        else if (pl->second == nullptr) continue;

        // If we are iterating over a player who has inputted their name, proceed
        else if (pl->second->getLoadState() == Player::POSTLOADED)
        {
            playerPacketController->GetPacket(ID_PLAYER_BASEINFO)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_STATS_DYNAMIC)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_ATTRIBUTE)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_SKILL)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_POSITION)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_CELL_CHANGE)->setPlayer(pl->second);
            playerPacketController->GetPacket(ID_PLAYER_EQUIPMENT)->setPlayer(pl->second);

            playerPacketController->GetPacket(ID_PLAYER_BASEINFO)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_STATS_DYNAMIC)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_ATTRIBUTE)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_SKILL)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_POSITION)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_CELL_CHANGE)->Send(guid);
            playerPacketController->GetPacket(ID_PLAYER_EQUIPMENT)->Send(guid);
        }
    }

    LOG_APPEND(TimedLog::LOG_WARN, "- Done");

}

void Networking::disconnectPlayer(RakNet::RakNetGUID guid)
{
    removePreviewSnapshot(guid);
    Player *player = Players::getPlayer(guid);
    if (!player)
        return;
    Script::Call<Script::CallbackIdentity("OnPlayerDisconnect")>(player->getId());

    playerPacketController->GetPacket(ID_USER_DISCONNECTED)->setPlayer(player);
    playerPacketController->GetPacket(ID_USER_DISCONNECTED)->Send(true);
    Players::deletePlayer(guid);
}

PlayerPacketController *Networking::getPlayerPacketController() const
{
    return playerPacketController;
}

ActorPacketController *Networking::getActorPacketController() const
{
    return actorPacketController;
}

ObjectPacketController *Networking::getObjectPacketController() const
{
    return objectPacketController;
}

WorldstatePacketController *Networking::getWorldstatePacketController() const
{
    return worldstatePacketController;
}

BaseActorList *Networking::getReceivedActorList()
{
    return &baseActorList;
}

BaseObjectList *Networking::getReceivedObjectList()
{
    return &baseObjectList;
}

BaseWorldstate *Networking::getReceivedWorldstate()
{
    return &baseWorldstate;
}

int Networking::getCurrentMpNum()
{
    return currentMpNum;
}

void Networking::setCurrentMpNum(int value)
{
    currentMpNum = value;
}

int Networking::incrementMpNum()
{
    currentMpNum++;
    Script::Call<Script::CallbackIdentity("OnMpNumIncrement")>(currentMpNum);
    return currentMpNum;
}

bool Networking::getDataFileEnforcementState()
{
    return dataFileEnforcementState;
}

void Networking::setDataFileEnforcementState(bool state)
{
    dataFileEnforcementState = state;
}

bool Networking::getScriptErrorIgnoringState()
{
    return scriptErrorIgnoringState;
}

void Networking::setScriptErrorIgnoringState(bool state)
{
    scriptErrorIgnoringState = state;
}

const Networking &Networking::get()
{
    return *sThis;
}


Networking *Networking::getPtr()
{
    return sThis;
}

RakNet::SystemAddress Networking::getSystemAddress(RakNet::RakNetGUID guid)
{
    return peer->GetSystemAddressFromGuid(guid);
}

void Networking::stopServer(int code)
{
    running = false;
    exitCode = code;
}

void signalHandler(int signum) 
{
    std::cout << "Interrupt signal (" << signum << ") received.\n";
    //15 is SIGTERM(Normal OS stop call), 2 is SIGINT(Ctrl+C)
    if(signum == 15 || signum == 2)
    {
        killLoop = true;
    }
}

void Networking::configureWorldStorage(const std::filesystem::path& path, const std::string& identity, bool initializeEmpty, bool allowRollback)
{
    if (path.empty())
    {
        if (!identity.empty()) throw std::runtime_error("--world-save-id requires --world-save");
        return;
    }
    if (!validWorldStorageId(identity)) throw std::runtime_error("--world-save requires a nonempty ASCII --world-save-id");
    PersistentWorld loaded;
    const auto source = loadPersistentWorld(path, identity, loaded, allowRollback);
    worldRecovered = source != WorldLoadSource::NewWorld;
    worldStorageDirty = source == WorldLoadSource::Backup || (initializeEmpty && source == WorldLoadSource::NewWorld);
    if (source == WorldLoadSource::Backup)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "MT_WORLD_STORAGE_BACKUP_LOADED");
    else if (source == WorldLoadSource::RecoveredTemporary || source == WorldLoadSource::RecoveredBackupTemporary)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "MT_WORLD_STORAGE_STAGED_RECOVERED %s",
            source == WorldLoadSource::RecoveredTemporary ? "primary" : "backup");
    for (const auto& [cell, progress] : loaded.cells)
        if (progress.archive) recoveredCells.insert(cell);
    if (!questAuthority.restore(loaded.quests)) throw std::runtime_error("Invalid persisted quest archive");
    sharedWorld.checkpoint = std::move(loaded.world);
    regionalWeather.states = std::move(loaded.weather);
    sharedGlobals.checkpoint = std::move(loaded.globals);
    cellProgress.cells = std::move(loaded.cells);
    transferReceipts = std::move(loaded.receipts);
    const auto now = std::chrono::steady_clock::now();
    for (auto& [key, receipt] : transferReceipts)
    {
        receipt.received = now;
        if (receipt.status == TransferStatus::Accepted)
            if (receipt.request.op != ContainerOp::GroundTake && receipt.request.op != ContainerOp::GroundDrop)
                transferredContainers[receipt.request.cell].insert(receipt.request.key);
    }
    if (!transferReceipts.empty())
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_TRANSFER_RECEIPTS_RESTORED count=%u",
            static_cast<unsigned>(transferReceipts.size()));
    // Disk snapshots contain no live owners; transport sequence and lease maps stay empty.
    worldStoragePath = path;
    worldStorageIdentity = identity;
    nextWorldStorageSave = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_WORLD_STORAGE_READY cells=%u regions=%u",
        static_cast<unsigned>(cellProgress.cells.size()), static_cast<unsigned>(regionalWeather.states.size()));
}

bool Networking::flushWorldStorage()
{
    if (worldStoragePath.empty() || !worldStorageDirty) return true;
    try
    {
        const PersistentWorld state{sharedWorld.checkpoint, regionalWeather.states, sharedGlobals.checkpoint,
            cellProgress.cells, questAuthority.persistentQuests(), transferReceipts};
        savePersistentWorld(worldStoragePath, worldStorageIdentity, state);
        worldStorageDirty = false;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_WORLD_STORAGE_SAVED");
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "MT_WORLD_STORAGE_SAVE_FAILED %s", e.what());
        return false;
    }
}

int Networking::mainLoop(bool headless, const std::function<void()>& discoveryTick)
{
    auto nextReceiptExpiry = std::chrono::steady_clock::now();
    RakNet::Packet *packet;

#ifndef _WIN32
    struct sigaction sigIntHandler;
    
    sigIntHandler.sa_handler = signalHandler;
    sigemptyset(&sigIntHandler.sa_mask);
    sigIntHandler.sa_flags = 0;
#endif
    
    ServerRuntimeWindow runtimeWindow;
    auto nextAuthoritySweep = RuntimeClock::now();
    auto nextRuntimeReport = nextAuthoritySweep + std::chrono::seconds(30);
    const auto reportRuntime = [&]() {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO,
            "MT_RUNTIME_STATS ticks=%llu packets=%llu budgetStops=%llu maxWorkUs=%llu maxSaveUs=%llu",
            static_cast<unsigned long long>(runtimeWindow.ticks),
            static_cast<unsigned long long>(runtimeWindow.packets),
            static_cast<unsigned long long>(runtimeWindow.budgetStops),
            static_cast<unsigned long long>(runtimeWindow.maxWorkUs),
            static_cast<unsigned long long>(runtimeWindow.maxSaveUs));
        runtimeWindow = {};
    };
    while (running && !killLoop)
    {
        if (discoveryTick) discoveryTick();
        if (!running || killLoop) break;
        const auto questNow = RuntimeClock::now();
        if (questNow >= nextAuthoritySweep)
        {
            expireNpcAuthority(questNow);
            expireObjectAuthority(questNow);
            nextAuthoritySweep = questNow + authoritySweepInterval;
        }
        if (sharedWorld.expire(questNow)) broadcastSharedWorld();
        if (questNow >= nextReceiptExpiry)
        {
            // A persistent server must not discard receipt evidence by age.
            // Session-only servers retain the original disconnected expiry policy.
            if (worldStoragePath.empty() && std::erase_if(transferReceipts, [&](const auto& entry) {
                    return questNow - entry.second.received > std::chrono::minutes(10)
                        && !previewPlayers.contains(RakNet::RakNetGUID(entry.first.first));
                })) worldStorageDirty = true;
            nextReceiptExpiry = questNow + std::chrono::seconds(5);
        }
        if (!worldStoragePath.empty() && questNow >= nextWorldStorageSave)
        {
            const auto saveStart = RuntimeClock::now();
            const bool saved = flushWorldStorage();
            const auto saveEnd = RuntimeClock::now();
            runtimeWindow.recordSave(saveEnd - saveStart);
            // Keep dirty data and retry failed writes promptly, without a busy loop.
            nextWorldStorageSave = saveEnd + (saved ? std::chrono::seconds(10) : std::chrono::seconds(5));
        }
        if (questNow >= nextQuestAuthorityRefresh)
        {
            reconcileWorldAuthority(questNow);
            regionalWeather.expire(questNow, [this](const auto& weather) { broadcastRegionWeather(weather); });
            nextQuestAuthorityRefresh = questNow + std::chrono::seconds(1);
        }
#ifndef _WIN32
        sigaction(SIGTERM, &sigIntHandler, NULL);
        sigaction(SIGINT, &sigIntHandler, NULL);
#endif
        if (!headless && kbhit() && getch() == '\n')
            break;
        PacketDrainBudget budget(RuntimeClock::now());
        bool drained = false;
        // Test the budget before receiving: never dequeue an unprocessed packet.
        for (; running && !killLoop && budget.canReceive(RuntimeClock::now()); peer->DeallocatePacket(packet))
        {
            packet = peer->Receive();
            if (!packet) { drained = true; break; }
            budget.recordPacket();
            if (!packet->data || packet->length == 0)
                continue;
            if (getMasterClient() && getMasterClient()->Process(packet))
                continue;

            switch (packet->data[0])
            {
                case ID_REMOTE_DISCONNECTION_NOTIFICATION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has disconnected", packet->systemAddress.ToString());
                    break;
                case ID_REMOTE_CONNECTION_LOST:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has lost connection", packet->systemAddress.ToString());
                    break;
                case ID_REMOTE_NEW_INCOMING_CONNECTION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has connected", packet->systemAddress.ToString());
                    break;
                case ID_CONNECTION_REQUEST_ACCEPTED:    // client to server
                {
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Our connection request has been accepted");
                    break;
                }
                case ID_NEW_INCOMING_CONNECTION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "A connection is incoming from %s", packet->systemAddress.ToString());
                    break;
                case ID_NO_FREE_INCOMING_CONNECTIONS:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "The server is full");
                    break;
                case ID_DISCONNECTION_NOTIFICATION:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN,  "Client at %s has disconnected", packet->systemAddress.ToString());
                    disconnectPlayer(packet->guid);
                    break;
                case ID_CONNECTION_LOST:
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Client at %s has lost connection", packet->systemAddress.ToString());
                    disconnectPlayer(packet->guid);
                    break;
                case ID_SND_RECEIPT_ACKED:
                case ID_CONNECTED_PING:
                case ID_UNCONNECTED_PING:
                    break;
                default:
                {
                    if (packet->length < 1 + RakNet::RakNetGUID::size())
                        break;
                    RakNet::BitStream bsIn(&packet->data[1], packet->length - 1, false);
                    bsIn.IgnoreBytes((unsigned int) RakNet::RakNetGUID::size()); // Ignore GUID from received packet


                    if (Players::doesPlayerExist(packet->guid))
                        update(packet, bsIn);
                    else
                        preInit(packet, bsIn);
                    break;
                }
            }
        }
        const bool budgetStopped = !drained && running && !killLoop && !budget.canReceive(RuntimeClock::now());
        TimerAPI::Tick();
        const auto workEnd = RuntimeClock::now();
        runtimeWindow.recordTick(budget.processed(), budgetStopped, workEnd - questNow);
        if (workEnd >= nextRuntimeReport)
        {
            reportRuntime();
            nextRuntimeReport = workEnd + std::chrono::seconds(30);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    TimerAPI::Terminate();
    const auto saveStart = RuntimeClock::now();
    if (!flushWorldStorage() && exitCode == 0) exitCode = 1;
    runtimeWindow.recordSave(RuntimeClock::now() - saveStart);
    reportRuntime();
    return exitCode;
}

void Networking::kickPlayer(RakNet::RakNetGUID guid, bool sendNotification)
{
    peer->CloseConnection(guid, sendNotification);
}

void Networking::banAddress(const char *ipAddress)
{
    peer->AddToBanList(ipAddress);
}

void Networking::unbanAddress(const char *ipAddress)
{
    peer->RemoveFromBanList(ipAddress);
}

unsigned short Networking::numberOfConnections() const
{
    return peer->NumberOfConnections();
}

unsigned int Networking::maxConnections() const
{
    return peer->GetMaximumIncomingConnections();
}

int Networking::getAvgPing(RakNet::AddressOrGUID addr) const
{
    return peer->GetAveragePing(addr);
}

unsigned short Networking::getPort() const
{
    return peer->GetMyBoundAddress().GetPort();
}

MasterClient *Networking::getMasterClient()
{
    return mclient;
}

void Networking::InitQuery(std::string queryAddr, unsigned short queryPort)
{
    mclient = new MasterClient(peer, queryAddr, queryPort);
}

void Networking::postInit()
{
    Script::Call<Script::CallbackIdentity("OnRequestDataFileList")>();
    Script::Call<Script::CallbackIdentity("OnServerPostInit")>();
}

PacketPreInit::PluginContainer &Networking::getSamples()
{
    return samples;
}
