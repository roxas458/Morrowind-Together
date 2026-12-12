#pragma once
#include <components/openmw-mp/WorldStorage.hpp>
#include <source_location>
#include "RecoveryAudit.hpp"

namespace mwmp
{
    inline void requireWorldStorageTest(bool value, const std::source_location location = std::source_location::current())
    {
        if (!value) throw std::runtime_error("World storage self-test assertion failed at line "
            + std::to_string(location.line()));
    }

    inline void testWorldStorage(const std::filesystem::path& directory)
    {
        namespace fs = std::filesystem;
        using Status = WorldStorageStatus;
        if (!fs::create_directory(directory)) throw std::runtime_error("Self-test requires a new directory");
        const auto path = directory / "fixture.mtw";
        const std::string identity = "mt-storage-fixture";
        PersistentWorld state;
        state.world = {4, 17, {12, 8.f, 30.f, 1, 2, 0.25f}};
        state.weather.emplace("bitter coast region", RegionWeatherState{3, 17, "bitter coast region", 4});
        state.globals = {2, 17, {{"mt_shared_short", {'s', 2}}, {"mt_shared_long", {'l', 12345}},
            {"mt_shared_float", {'f', 1.25}}}};
        const auto cell = PlayerCell::interior("mt-storage-fixture");
        ObjectState item{0, 99, "fixture-item", ObjectKind::GroundItem, true, 0};
        state.cells.emplace(cell, CellProgress{2, cell, 1, ObjectBatch{1, cell, {item}, true}});
        JournalValues quest;
        quest.quests.emplace("fixture-quest", QuestProgress{20, true});
        quest.history = {{"fixture-quest", "info-10", 10}, {"fixture-quest", "info-20", 20}};
        quest.rewards.push_back({quest.history.back(), {{"gold_001", 100}}});
        QuestAuthorityRegistry registry;
        PlayerJournal report{1, quest};
        requireWorldStorageTest(registry.refresh({{17, &report}}) && registry.storageChanged);
        ++report.revision;
        requireWorldStorageTest(registry.refresh({{17, &report}}) && !registry.storageChanged);
        QuestAuthorityRegistry disputed;
        PlayerJournal divergent = report;
        divergent.values.history.back().info = "different-info";
        divergent.values.rewards.clear();
        // RC2.10 publishes an initial conflict for diagnostics without committing
        // either branch to disk. A changed snapshot is not a storage mutation.
        requireWorldStorageTest(disputed.refresh({{17, &report}, {18, &divergent}})
            && !disputed.storageChanged && disputed.tracks.empty()
            && disputed.persistentQuests().empty() && validQuestAuthority(disputed.snapshot));
        const auto& conflict = disputed.snapshot.entries.at("fixture-quest");
        requireWorldStorageTest(conflict.status == QuestAuthorityStatus::Conflict
            && !conflict.owner && !conflict.journalRevision && !conflict.rewardObserved);
        requireWorldStorageTest(!disputed.refresh({{17, &report}, {18, &divergent}})
            && !disputed.storageChanged && disputed.persistentQuests().empty());
        state.quests = registry.persistentQuests();
        requireWorldStorageTest(state.quests.size() == 1 && state.quests.at("fixture-quest") == quest);
        PersistentWorld loaded;
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Missing);
        savePersistentWorld(path, identity, state);
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Valid);
        requireWorldStorageTest(loaded.world.revision == 4 && !loaded.world.owner && loaded.world.values == state.world.values
            && loaded.globals.revision == 2 && !loaded.globals.owner && loaded.globals.values == state.globals.values
            && loaded.weather.size() == 1 && !loaded.weather.begin()->second.owner && loaded.weather.begin()->second.target == 4
            && loaded.cells.size() == 1 && loaded.cells.at(cell).archive
            && loaded.cells.at(cell).archive->objects == state.cells.at(cell).archive->objects
            && loaded.quests == state.quests);
        QuestAuthorityRegistry restored;
        requireWorldStorageTest(restored.restore(loaded.quests));
        const auto& frozen = restored.snapshot.entries.at("fixture-quest");
        requireWorldStorageTest(!frozen.owner && !frozen.journalRevision && !frozen.rewardObserved
            && frozen.status == QuestAuthorityStatus::Frozen && frozen.finished && frozen.stage.index == 20);
        PlayerJournal stale{1, {}};
        stale.values.quests.emplace("fixture-quest", QuestProgress{10, false});
        stale.values.history.push_back(quest.history.front());
        restored.refresh({{18, &stale}});
        requireWorldStorageTest(restored.snapshot.entries.at("fixture-quest").status != QuestAuthorityStatus::Active
            && restored.persistentQuests() == state.quests);
        PlayerJournal compatible{2, quest};
        compatible.values.rewards.clear();
        requireWorldStorageTest(restored.refresh({{18, &compatible}}) && !restored.storageChanged);
        requireWorldStorageTest(restored.snapshot.entries.at("fixture-quest").owner == 18
            && restored.snapshot.entries.at("fixture-quest").status == QuestAuthorityStatus::Active
            && restored.persistentQuests() == state.quests);
        ++compatible.revision;
        compatible.values.rewards = quest.rewards;
        compatible.values.rewards.front().gains.at("gold_001") = 101;
        requireWorldStorageTest(restored.refresh({{18, &compatible}}));
        const auto conflicting = restored.persistentQuests().at("fixture-quest");
        requireWorldStorageTest(restored.storageChanged && !conflicting.rewardHistoryComplete && conflicting.rewards == quest.rewards
            && !restored.snapshot.entries.at("fixture-quest").rewardObserved);
        auto invalid = quest; invalid.rewards.front().stage.index = 30;
        requireWorldStorageTest(!validPersistentQuest("fixture-quest", invalid));
        state.world.revision = 5; state.world.values.hour = 9.f;
        savePersistentWorld(path, identity, state);
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Valid && loaded.world.values.hour == 9.f);
        const auto backup = storageSibling(path, ".bak");
        requireWorldStorageTest(readPersistentWorld(backup, identity, loaded) == Status::Valid && loaded.world.values.hour == 8.f);
        requireWorldStorageTest(readPersistentWorld(path, "different-profile", loaded) == Status::WrongIdentity);
        bool refused = false;
        try { savePersistentWorld(path, "different-profile", state); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused);
        {
            std::ofstream corrupt(path, std::ios::binary | std::ios::trunc);
            corrupt << "invalid fixture";
        }
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Invalid
            && readPersistentWorld(backup, identity, loaded) == Status::Valid);
        savePersistentWorld(path, identity, loaded);
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Valid && loaded.world.values.hour == 8.f
            && readPersistentWorld(backup, identity, loaded) == Status::Valid && loaded.world.values.hour == 8.f);
        WorldStorageBytes bytes;
        requireWorldStorageTest(encodePersistentWorld(state, identity, bytes));
        bytes.back() ^= 1;
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::Invalid);
        requireWorldStorageTest(encodePersistentWorld(state, identity, bytes));
        // A v1 save has no quest records and remains readable.
        auto legacy = state; legacy.quests.clear();
        requireWorldStorageTest(encodePersistentWorld(legacy, identity, bytes));
        bytes[worldStorageMagic.size()] = 1;
        bytes.resize(bytes.size() - 4);
        storageU32(bytes, worldStorageChecksum(bytes, bytes.size()));
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::Valid
            && loaded.quests.empty() && loaded.world.values == state.world.values);
        requireWorldStorageTest(encodePersistentWorld(state, identity, bytes));
        // V2 contains the journal history but no transaction receipts.
        bytes[worldStorageMagic.size()] = 2;
        bytes.resize(bytes.size() - 4);
        storageU32(bytes, worldStorageChecksum(bytes, bytes.size()));
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::Valid
            && loaded.quests == state.quests && loaded.receipts.empty());
        bytes[worldStorageMagic.size()] = worldStorageVersion + 1;
        bytes.resize(bytes.size() - 4);
        storageU32(bytes, worldStorageChecksum(bytes, bytes.size()));
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::UnsupportedVersion);
        // RC4.2 preserves multiple exact receipts for the same transport origin.
        auto history = state;
        ContainerTransfer first{17, 1, cell, {0, 99}, "fixture-item", 2, 1, ContainerOp::GroundTake, "fixture-item", 1};
        auto second = first; second.sequence = 2; second.cellRevision = 3;
        requireWorldStorageTest(validTransfer(first) && validTransfer(second));
        history.receipts.emplace(receiptKey(first), TransferReceipt{first, TransferStatus::Accepted, {}});
        history.receipts.emplace(receiptKey(second), TransferReceipt{second, TransferStatus::Conflict, {}});
        requireWorldStorageTest(!newerTransferSequence(history.receipts, first) && !newerTransferSequence(history.receipts, second));
        auto third = second; third.sequence = 3;
        requireWorldStorageTest(newerTransferSequence(history.receipts, third));
        const auto historyPath = directory / "receipt-history.mtw";
        savePersistentWorld(historyPath, identity, history);
        requireWorldStorageTest(readPersistentWorld(historyPath, identity, loaded) == Status::Valid
            && loaded.receipts.size() == 2 && lookupTransfer(loaded.receipts.at(receiptKey(first)), first) == TransferStatus::Accepted
            && lookupTransfer(loaded.receipts.at(receiptKey(second)), second) == TransferStatus::Conflict);
        const auto record = std::string("MT2 17 1 2 ") + ClientSaveFence::hex(
            "server localhost 25565\nbase-save \n" + recoveryRequestFields(first));
        requireWorldStorageTest(matchRecoveryLine(record, loaded.receipts) == RecoveryMatch::Accepted);
        requireWorldStorageTest(matchRecoveryLine("MT1 17 1 2", loaded.receipts) == RecoveryMatch::LegacyUnverified);
        requireWorldStorageTest(matchRecoveryLine("MT1 17 99 2", loaded.receipts) == RecoveryMatch::Missing);
        requireWorldStorageTest(matchRecoveryLine("MT2 17 1 2 zz", loaded.receipts) == RecoveryMatch::Malformed);
        auto different = first; different.count = 2;
        requireWorldStorageTest(matchRecoveryLine(std::string("MT2 17 1 2 ") + ClientSaveFence::hex(
            "server localhost 25565\nbase-save \n" + recoveryRequestFields(different)), loaded.receipts) == RecoveryMatch::Mismatch);
        // Old format supports one receipt per origin; duplicate origins are not a valid v7 archive.
        requireWorldStorageTest(encodePersistentWorld(history, identity, bytes));
        bytes[worldStorageMagic.size()] = 7;
        bytes.resize(bytes.size() - 4);
        storageU32(bytes, worldStorageChecksum(bytes, bytes.size()));
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::Invalid);
        history.receipts.erase(receiptKey(second));
        requireWorldStorageTest(encodePersistentWorld(history, identity, bytes));
        bytes[worldStorageMagic.size()] = 7;
        bytes.resize(bytes.size() - 4);
        storageU32(bytes, worldStorageChecksum(bytes, bytes.size()));
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::Valid && loaded.receipts.size() == 1);
        // Keep the valid primary intact even if a different world occupies its backup path.
        const auto other = directory / "other.mtw";
        savePersistentWorld(other, "different-profile", state);
        fs::copy_file(other, backup, fs::copy_options::overwrite_existing);
        refused = false;
        try { savePersistentWorld(path, identity, state); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && readPersistentWorld(path, identity, loaded) == Status::Valid
            && loaded.world.values.hour == 8.f && readPersistentWorld(backup, "different-profile", loaded) == Status::Valid);

        // Startup must refuse incompatible generations before admitting players.
        refused = false;
        try { loadPersistentWorld(path, identity, loaded); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused);
        const auto recovery = directory / "interrupted.mtw";
        const auto recoveryBackup = storageSibling(recovery, ".bak");
        const auto recoveryStage = storageSibling(recovery, ".tmp");
        const auto recoveryBackupStage = storageSibling(recovery, ".bak.tmp");
        requireWorldStorageTest(loadPersistentWorld(recovery, identity, loaded) == WorldLoadSource::NewWorld
            && !loaded.world.revision);
        savePersistentWorld(recovery, identity, state);
        fs::rename(recovery, recoveryStage);
        // A direct save must not truncate the only valid staged generation.
        refused = false;
        try { savePersistentWorld(recovery, identity, state); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && readPersistentWorld(recoveryStage, identity, loaded) == Status::Valid);
        requireWorldStorageTest(loadPersistentWorld(recovery, identity, loaded) == WorldLoadSource::RecoveredTemporary
            && loaded.world.values.hour == 9.f && loaded.quests == state.quests
            && !fs::exists(recoveryStage));
        requireWorldStorageTest(readPersistentWorld(recovery, identity, loaded) == Status::Valid);
        auto newer = state;
        ++newer.world.revision; newer.world.values.hour = 10.f;
        savePersistentWorld(recovery, identity, newer);
        fs::copy_file(recovery, recoveryStage);
        requireWorldStorageTest(loadPersistentWorld(recovery, identity, loaded) == WorldLoadSource::Primary
            && loaded.world.values.hour == 10.f);
        { std::ofstream corrupt(recovery, std::ios::binary | std::ios::trunc); corrupt << "invalid"; }
        refused = false;
        try { loadPersistentWorld(recovery, identity, loaded); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && readPersistentWorld(recovery, identity, loaded) == Status::Invalid
            && fs::exists(recoveryStage));
        requireWorldStorageTest(loadPersistentWorld(recovery, identity, loaded, true) == WorldLoadSource::Backup
            && loaded.world.values.hour == 9.f && fs::exists(recoveryStage));
        fs::remove(recoveryBackup);
        refused = false;
        try { loadPersistentWorld(recovery, identity, loaded); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && fs::exists(recoveryStage));
        requireWorldStorageTest(loadPersistentWorld(recovery, identity, loaded, true) == WorldLoadSource::RecoveredTemporary
            && loaded.world.values.hour == 10.f && !fs::exists(recoveryStage));
        fs::rename(recovery, recoveryBackupStage);
        refused = false;
        try { loadPersistentWorld(recovery, identity, loaded); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && fs::exists(recoveryBackupStage) && !fs::exists(recovery));
        requireWorldStorageTest(loadPersistentWorld(recovery, identity, loaded, true) == WorldLoadSource::RecoveredBackupTemporary
            && loaded.world.values.hour == 10.f && !fs::exists(recoveryBackupStage));
        // Wrong-identity staged files are preserved even beside a valid primary.
        fs::copy_file(other, recoveryStage);
        refused = false;
        try { savePersistentWorld(recovery, identity, state); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && readPersistentWorld(recoveryStage, "different-profile", loaded) == Status::Valid
            && readPersistentWorld(recovery, identity, loaded) == Status::Valid && loaded.world.values.hour == 10.f);
        fs::remove(recoveryStage);
        fs::remove(recovery);
        { std::ofstream corrupt(recoveryStage, std::ios::binary | std::ios::trunc); corrupt << "partial"; }
        refused = false;
        try { loadPersistentWorld(recovery, identity, loaded); } catch (const std::exception&) { refused = true; }
        requireWorldStorageTest(refused && !fs::exists(recovery) && fs::exists(recoveryStage));
    }
}
