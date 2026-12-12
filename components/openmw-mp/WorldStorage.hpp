#pragma once
#include <components/openmw-mp/Packets/Worldstate/WorldSync.hpp>
#include <components/openmw-mp/Packets/Worldstate/RegionalWeather.hpp>
#include <components/openmw-mp/Packets/Worldstate/GlobalSync.hpp>
#include <components/openmw-mp/Packets/Worldstate/CellProgress.hpp>
#include <components/openmw-mp/QuestAuthority.hpp>
#include <components/openmw-mp/Packets/Object/ContainerTransfer.hpp>
#include <components/openmw-mp/Packets/Player/PlayerJournal.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <string_view>
#include <iterator>
#include <limits>

namespace mwmp
{
    using TransferReceiptKey = std::pair<RemotePlayerId, std::uint32_t>;
    using TransferReceiptHistory = std::map<TransferReceiptKey, TransferReceipt>;
    inline TransferReceiptKey receiptKey(const ContainerTransfer& request) { return {request.origin, request.sequence}; }

    inline bool newerTransferSequence(const TransferReceiptHistory& history, const ContainerTransfer& request)
    {
        const auto next = history.upper_bound({request.origin, std::numeric_limits<std::uint32_t>::max()});
        if (next == history.begin()) return true;
        const auto last = std::prev(next);
        return last->first.first != request.origin || last->first.second < request.sequence;
    }

    struct PersistentWorld
    {
        SharedWorld world;
        RegionalWeather weather;
        GlobalCheckpoint globals;
        CellProgressMap cells;
        PersistentQuests quests;
        // The original transport number is an idempotency key only. No live
        // sessions, inventory grants, timestamps or leases are restored.
        TransferReceiptHistory receipts;
    };
    using WorldStorageBytes = std::vector<unsigned char>;
    inline constexpr std::string_view worldStorageMagic = "MTWORLD1";
    inline constexpr std::uint32_t worldStorageVersion = 8;
    inline constexpr unsigned maxTransferReceipts = 16384;
    inline constexpr unsigned legacyMaxTransferReceipts = 4096;
    inline constexpr std::size_t maxWorldStorageBytes = 24u * 1024u * 1024u;
    inline constexpr unsigned maxStorageRecordBytes = maxJournalPacketBytes;
    enum class WorldStorageStatus { Missing, Valid, Invalid, WrongIdentity, UnsupportedVersion };

    inline bool validWorldStorageId(std::string_view id)
    {
        if (id.empty() || id.size() > 128) return false;
        for (unsigned char c : id)
            if (c < 33 || c > 126) return false;
        return true;
    }
    inline void storageU32(WorldStorageBytes& out, std::uint32_t value)
    {
        for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>(value >> (i * 8)));
    }
    inline bool storageReadU32(const WorldStorageBytes& in, std::size_t& pos, std::uint32_t& value)
    {
        if (pos > in.size() || in.size() - pos < 4) return false;
        value = 0;
        for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(in[pos++]) << (i * 8);
        return true;
    }
    inline std::uint32_t worldStorageChecksum(const WorldStorageBytes& bytes, std::size_t end)
    {
        std::uint32_t hash = 2166136261u;
        for (std::size_t i = 0; i < end; ++i) { hash ^= bytes[i]; hash *= 16777619u; }
        return hash; // accidental corruption detection, not a cryptographic signature
    }
    inline bool appendStoragePacket(WorldStorageBytes& out, RakNet::BitStream& packet)
    {
        const auto count = packet.GetNumberOfBytesUsed();
        if (!count || count > maxStorageRecordBytes || out.size() + count + 8 > maxWorldStorageBytes) return false;
        storageU32(out, count);
        out.insert(out.end(), packet.GetData(), packet.GetData() + count);
        return true;
    }
    inline bool encodePersistentWorld(const PersistentWorld& state, std::string_view identity, WorldStorageBytes& result)
    {
        if (!validWorldStorageId(identity) || state.weather.size() > maxWeatherRegions || state.cells.size() > maxProgressCells
            || state.quests.size() > maxAuthorityQuests || state.receipts.size() > maxTransferReceipts) return false;
        WorldStorageBytes out(worldStorageMagic.begin(), worldStorageMagic.end());
        storageU32(out, worldStorageVersion);
        storageU32(out, static_cast<std::uint32_t>(identity.size()));
        out.insert(out.end(), identity.begin(), identity.end());
        storageU32(out, static_cast<std::uint32_t>(state.weather.size() + state.cells.size() + state.quests.size() + state.receipts.size()
            + (state.world.revision ? 1 : 0) + (state.globals.revision ? 1 : 0)));
        const RakNet::RakNetGUID diskGuid{};
        if (state.world.revision)
        {
            auto value = state.world; value.owner = 0;
            RakNet::BitStream packet;
            if (!writeSharedWorld(packet, diskGuid, value) || !appendStoragePacket(out, packet)) return false;
        }
        if (state.globals.revision)
        {
            auto value = state.globals; value.owner = 0;
            RakNet::BitStream packet;
            if (!writeGlobals(packet, diskGuid, value) || !appendStoragePacket(out, packet)) return false;
        }
        for (const auto& [id, source] : state.weather)
        {
            auto value = source; value.owner = 0;
            RakNet::BitStream packet;
            if (id != value.region || !writeRegionWeather(packet, diskGuid, value) || !appendStoragePacket(out, packet)) return false;
        }
        for (const auto& [cell, value] : state.cells)
        {
            RakNet::BitStream packet;
            if (cell != value.cell || !writeCellProgress(packet, diskGuid, value) || !appendStoragePacket(out, packet)) return false;
        }
        for (const auto& [id, values] : state.quests)
        {
            RakNet::BitStream packet;
            // Journal codec reused exclusively as a disk record, never replayed as a player's journal.
            if (!validPersistentQuest(id, values) || !writeJournal(packet, diskGuid, {1, values})
                || !appendStoragePacket(out, packet)) return false;
        }
        for (const auto& [key, receipt] : state.receipts)
        {
            RakNet::BitStream packet;
            if (key != receiptKey(receipt.request)
                || (receipt.status != TransferStatus::Accepted && receipt.status != TransferStatus::Conflict)
                || !writeTransfer(packet, diskGuid, receipt.status, receipt.request)
                || !appendStoragePacket(out, packet)) return false;
        }
        storageU32(out, worldStorageChecksum(out, out.size()));
        result = std::move(out); return true;
    }

    inline WorldStorageStatus decodePersistentWorld(WorldStorageBytes& bytes, std::string_view identity, PersistentWorld& result)
    {
        using Status = WorldStorageStatus;
        if (!validWorldStorageId(identity) || bytes.size() < worldStorageMagic.size() + 16
            || bytes.size() > maxWorldStorageBytes
            || !std::equal(worldStorageMagic.begin(), worldStorageMagic.end(), bytes.begin())) return Status::Invalid;
        const auto end = bytes.size() - 4;
        std::size_t checksumPos = end;
        std::uint32_t checksum{};
        if (!storageReadU32(bytes, checksumPos, checksum) || checksum != worldStorageChecksum(bytes, end)) return Status::Invalid;
        std::size_t pos = worldStorageMagic.size();
        std::uint32_t version{}, idLength{}, count{};
        if (!storageReadU32(bytes, pos, version)) return Status::Invalid;
        if (version < 1 || version > worldStorageVersion) return Status::UnsupportedVersion;
        if (!storageReadU32(bytes, pos, idLength) || !idLength || idLength > 128 || pos > end || idLength > end - pos)
            return Status::Invalid;
        const std::string_view stored(reinterpret_cast<const char*>(bytes.data() + pos), idLength);
        if (!validWorldStorageId(stored)) return Status::Invalid;
        if (stored != identity) return Status::WrongIdentity;
        pos += idLength;
        const auto limit = maxWeatherRegions + maxProgressCells + 2 + (version >= 2 ? maxAuthorityQuests : 0)
            + (version >= 8 ? maxTransferReceipts : version >= 3 ? legacyMaxTransferReceipts : 0);
        if (!storageReadU32(bytes, pos, count) || count > limit || pos > end) return Status::Invalid;
        PersistentWorld state;
        const RakNet::RakNetGUID diskGuid{};
        for (unsigned i = 0; i < count; ++i)
        {
            std::uint32_t length{};
            if (!storageReadU32(bytes, pos, length) || !length || length > (version >= 2 ? maxStorageRecordBytes : maxCellProgressPacketBytes)
                || pos > end || length > end - pos) return Status::Invalid;
            RakNet::BitStream in(bytes.data() + pos, length, false);
            pos += length;
            unsigned char type{}; RakNet::RakNetGUID guid;
            if (!in.Read(type) || !in.Read(guid) || guid != diskGuid) return Status::Invalid;
            if (type == ID_MT_WORLD_STATE)
            {
                if (length > maxWorldPacketBytes || state.world.revision || !readSharedWorld(in, state.world) || state.world.owner) return Status::Invalid;
            }
            else if (type == ID_MT_GLOBAL_STATE)
            {
                if (length > maxGlobalPacketBytes || state.globals.revision || !readGlobals(in, state.globals) || state.globals.owner) return Status::Invalid;
            }
            else if (type == ID_MT_REGION_WEATHER_STATE)
            {
                RegionWeatherState v;
                if (length > maxRegionWeatherPacketBytes || state.weather.size() >= maxWeatherRegions || !readRegionWeather(in, v) || v.owner) return Status::Invalid;
                const auto key = v.region;
                if (!state.weather.emplace(key, std::move(v)).second) return Status::Invalid;
            }
            else if (type == ID_MT_CELL_PROGRESS)
            {
                CellProgress v;
                if (length > maxCellProgressPacketBytes || state.cells.size() >= maxProgressCells || !readCellProgress(in, guid, v)) return Status::Invalid;
                const auto key = v.cell;
                if (!state.cells.emplace(key, std::move(v)).second) return Status::Invalid;
            }
            else if (type == ID_MT_PLAYER_JOURNAL && version >= 2)
            {
                PlayerJournal journal;
                if (state.quests.size() >= maxAuthorityQuests || length > maxJournalPacketBytes
                    || !readJournal(in, journal) || journal.revision != 1 || journal.values.quests.size() != 1)
                    return Status::Invalid;
                const auto id = journal.values.quests.begin()->first;
                if (!validPersistentQuest(id, journal.values)
                    || !state.quests.emplace(id, std::move(journal.values)).second) return Status::Invalid;
            }
            else if (type == ID_MT_CONTAINER_TRANSFER && version >= 3)
            {
                TransferReceipt receipt{};
                if (state.receipts.size() >= (version >= 8 ? maxTransferReceipts : legacyMaxTransferReceipts) || length > maxTransferPacketBytes
                    || !readTransfer(in, receipt.status, receipt.request)
                    || (receipt.status != TransferStatus::Accepted && receipt.status != TransferStatus::Conflict))
                    return Status::Invalid;
                const auto key = receiptKey(receipt.request);
                if (version < 8)
                {
                    const auto prior = state.receipts.lower_bound({key.first, 0});
                    if (prior != state.receipts.end() && prior->first.first == key.first) return Status::Invalid;
                }
                if (!state.receipts.emplace(key, std::move(receipt)).second) return Status::Invalid;
            }
            else return Status::Invalid;
        }
        if (pos != end) return Status::Invalid;
        result = std::move(state);
        return Status::Valid;
    }

    inline std::filesystem::path storageSibling(const std::filesystem::path& path, const char* suffix)
    {
        auto result = path; result += suffix; return result;
    }
    inline WorldStorageStatus readPersistentWorld(const std::filesystem::path& path, std::string_view identity, PersistentWorld& result)
    {
        namespace fs = std::filesystem;
        if (!fs::exists(path)) return WorldStorageStatus::Missing;
        if (!fs::is_regular_file(path)) throw std::runtime_error("World storage path is not a regular file");
        const auto size = fs::file_size(path);
        if (!size || size > maxWorldStorageBytes) return WorldStorageStatus::Invalid;
        WorldStorageBytes bytes(static_cast<std::size_t>(size));
        std::ifstream in(path, std::ios::binary);
        if (!in || !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))
            || in.peek() != std::char_traits<char>::eof()) throw std::runtime_error("Cannot read world storage");
        return decodePersistentWorld(bytes, identity, result);
    }

    enum class WorldLoadSource { NewWorld, Primary, Backup, RecoveredTemporary, RecoveredBackupTemporary };

    inline bool incompatibleStorage(WorldStorageStatus status)
    {
        return status == WorldStorageStatus::WrongIdentity || status == WorldStorageStatus::UnsupportedVersion;
    }

    // Prefer a committed generation. Recover a verified staged file only when neither
    // committed generation is valid. Never silently overwrite another world or a future format.
    inline WorldLoadSource loadPersistentWorld(const std::filesystem::path& path, std::string_view identity,
        PersistentWorld& result, bool allowRollback = false)
    {
        namespace fs = std::filesystem;
        using Status = WorldStorageStatus;
        const auto backup = storageSibling(path, ".bak");
        const auto temporary = storageSibling(path, ".tmp");
        const auto backupTemp = storageSibling(path, ".bak.tmp");
        PersistentWorld primaryState, backupState, stagedState, stagedBackupState;
        const auto primary = readPersistentWorld(path, identity, primaryState);
        const auto previous = readPersistentWorld(backup, identity, backupState);
        const auto staged = readPersistentWorld(temporary, identity, stagedState);
        const auto stagedBackup = readPersistentWorld(backupTemp, identity, stagedBackupState);
        if (incompatibleStorage(primary) || incompatibleStorage(previous)
            || incompatibleStorage(staged) || incompatibleStorage(stagedBackup))
            throw std::runtime_error("World storage generation identity or format version mismatch");
        if (primary == Status::Valid)
        {
            result = std::move(primaryState);
            return WorldLoadSource::Primary;
        }
        if (previous == Status::Valid)
        {
            if (!allowRollback)
                throw std::runtime_error("Primary world unavailable; backup rollback requires explicit administrator approval");
            result = std::move(backupState);
            return WorldLoadSource::Backup;
        }
        if (staged == Status::Valid || stagedBackup == Status::Valid)
        {
            const bool useStaged = staged == Status::Valid;
            if (!allowRollback && (!useStaged || primary != Status::Missing
                || previous != Status::Missing || stagedBackup != Status::Missing))
                throw std::runtime_error("Ambiguous world recovery generations; explicit administrator approval required");
            // Atomic rename in the same directory; no truncation of the recovery source.
            fs::rename(useStaged ? temporary : backupTemp, path);
            result = useStaged ? std::move(stagedState) : std::move(stagedBackupState);
            return useStaged ? WorldLoadSource::RecoveredTemporary : WorldLoadSource::RecoveredBackupTemporary;
        }
        if (primary == Status::Missing && previous == Status::Missing
            && staged == Status::Missing && stagedBackup == Status::Missing)
        {
            result = {};
            return WorldLoadSource::NewWorld;
        }
        throw std::runtime_error("No valid matching world storage generation; refusing to overwrite");
    }

    // Only the configured server process may write this path. All paths stay on the same filesystem.
    inline void savePersistentWorld(const std::filesystem::path& path, std::string_view identity, const PersistentWorld& state)
    {
        namespace fs = std::filesystem;
        using Status = WorldStorageStatus;
        WorldStorageBytes bytes;
        if (!encodePersistentWorld(state, identity, bytes)) throw std::runtime_error("World storage encoding failed");
        PersistentWorld verified;
        if (decodePersistentWorld(bytes, identity, verified) != Status::Valid) throw std::runtime_error("World storage verification failed");
        const auto backup = storageSibling(path, ".bak");
        const auto temporary = storageSibling(path, ".tmp");
        const auto backupTemp = storageSibling(path, ".bak.tmp");
        const auto existing = readPersistentWorld(path, identity, verified);
        if (existing == Status::WrongIdentity || existing == Status::UnsupportedVersion)
            throw std::runtime_error("World storage identity or format version mismatch");
        const auto previous = readPersistentWorld(backup, identity, verified);
        // A valid primary must not silently overwrite an unrelated or newer backup.
        if (previous == Status::WrongIdentity || previous == Status::UnsupportedVersion)
            throw std::runtime_error("Backup identity or format version mismatch");
        if (existing != Status::Valid
            && ((existing == Status::Invalid && previous != Status::Valid) || previous == Status::Invalid))
            throw std::runtime_error("No valid matching world storage generation");
        const auto staged = readPersistentWorld(temporary, identity, verified);
        const auto stagedBackup = readPersistentWorld(backupTemp, identity, verified);
        if (incompatibleStorage(staged) || incompatibleStorage(stagedBackup))
            throw std::runtime_error("Temporary storage identity or format version mismatch");
        if (existing != Status::Valid && previous != Status::Valid
            && (staged == Status::Valid || stagedBackup == Status::Valid))
            throw std::runtime_error("Uncommitted world storage generation requires startup recovery");
        if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            if (!out || !out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
                throw std::runtime_error("Cannot write world storage temporary file");
            out.flush(); out.close();
            if (!out) throw std::runtime_error("Cannot flush world storage temporary file");
        }
        WorldStorageBytes readback;
        if (readPersistentWorld(temporary, identity, verified) != Status::Valid
            || !encodePersistentWorld(verified, identity, readback) || bytes != readback)
            throw std::runtime_error("Temporary world storage verification failed");
        if (existing == Status::Valid)
        {
            fs::copy_file(path, backupTemp, fs::copy_options::overwrite_existing);
            if (readPersistentWorld(backupTemp, identity, verified) != Status::Valid) throw std::runtime_error("Backup verification failed");
            fs::rename(backupTemp, backup);
        }
        fs::rename(temporary, path);
    }
}
