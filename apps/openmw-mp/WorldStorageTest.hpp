#pragma once
#include <components/openmw-mp/WorldStorage.hpp>

namespace mwmp
{
    inline void requireWorldStorageTest(bool value)
    {
        if (!value) throw std::runtime_error("World storage self-test assertion failed");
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
        PersistentWorld loaded;
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Missing);
        savePersistentWorld(path, identity, state);
        requireWorldStorageTest(readPersistentWorld(path, identity, loaded) == Status::Valid);
        requireWorldStorageTest(loaded.world.revision == 4 && !loaded.world.owner && loaded.world.values == state.world.values
            && loaded.globals.revision == 2 && !loaded.globals.owner && loaded.globals.values == state.globals.values
            && loaded.weather.size() == 1 && !loaded.weather.begin()->second.owner && loaded.weather.begin()->second.target == 4
            && loaded.cells.size() == 1 && loaded.cells.at(cell).archive
            && loaded.cells.at(cell).archive->objects == state.cells.at(cell).archive->objects);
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
        bytes[worldStorageMagic.size()] = 2;
        bytes.resize(bytes.size() - 4);
        storageU32(bytes, worldStorageChecksum(bytes, bytes.size()));
        requireWorldStorageTest(decodePersistentWorld(bytes, identity, loaded) == Status::UnsupportedVersion);
    }
}
