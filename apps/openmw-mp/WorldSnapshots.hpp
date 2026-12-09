#pragma once
#include "ManagedServer.hpp"
#include <components/openmw-mp/WorldStorage.hpp>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string_view>

namespace mwmp
{
    namespace fs = std::filesystem;
    inline bool validSnapshotId(std::string_view id)
    {
        return id.size()==32 && id.find_first_not_of("0123456789abcdef")==std::string_view::npos;
    }
    inline fs::path snapshotDirectory(const fs::path& world,std::string_view id)
    {
        if (!validSnapshotId(id)) throw std::runtime_error("Invalid snapshot ID");
        const auto root=world.parent_path()/"backups";
        if (fs::is_symlink(root)) throw std::runtime_error("Symbolic backup directory is not supported");
        const auto dir=root/std::string(id);
        if (fs::is_symlink(dir)) throw std::runtime_error("Symbolic snapshot directory is not supported");
        return dir;
    }
    inline fs::path newSnapshotDirectory(const fs::path& world,std::string_view id)
    {
        const auto dir=snapshotDirectory(world,id);
        fs::create_directories(dir.parent_path());
        if (!fs::create_directory(dir)) throw std::runtime_error("Snapshot already exists; refusing overwrite");
        return dir;
    }
    inline std::array<fs::path,4> generationPaths(const fs::path& world)
    {
        return {world,storageSibling(world,".bak"),storageSibling(world,".tmp"),storageSibling(world,".bak.tmp")};
    }
    // Read without invoking startup recovery. Never change the source generations.
    inline bool readSnapshotSource(const fs::path& world,std::string_view identity,PersistentWorld& result)
    {
        bool found=false;
        for (const auto& path:generationPaths(world))
        {
            if (fs::is_symlink(path)) throw std::runtime_error("Symbolic world generations are not supported");
            PersistentWorld state;
            const auto status=readPersistentWorld(path,identity,state);
            if (incompatibleStorage(status)) throw std::runtime_error("World generation has another identity or format");
            if (!found && status==WorldStorageStatus::Valid) { result=std::move(state); found=true; }
        }
        return found;
    }
    inline void createWorldSnapshot(const fs::path& world,std::string_view identity,std::string_view id)
    {
        if (world.filename()!="world.mtw" || !validWorldStorageId(identity))
            throw std::runtime_error("Invalid world path or identity");
        WorldFileLock lock(world);
        PersistentWorld state;
        if (!readSnapshotSource(world,identity,state))
            throw std::runtime_error("No valid world generation to back up");
        const auto dir=newSnapshotDirectory(world,id);
        savePersistentWorld(dir/"snapshot.mtw",identity,state);
    }
    inline void restoreWorldSnapshot(const fs::path& world,std::string_view identity,
        std::string_view id,std::string_view safetyId)
    {
        if (world.filename()!="world.mtw" || !validWorldStorageId(identity) || id==safetyId)
            throw std::runtime_error("Invalid restore request");
        WorldFileLock lock(world);
        const auto snapshot=snapshotDirectory(world,id)/"snapshot.mtw";
        if (fs::is_symlink(snapshot)) throw std::runtime_error("Symbolic snapshot is not supported");
        PersistentWorld chosen, previous;
        if (readPersistentWorld(snapshot,identity,chosen)!=WorldStorageStatus::Valid)
            throw std::runtime_error("Snapshot is corrupt or belongs to another world");
        const bool hasPrevious=readSnapshotSource(world,identity,previous);
        const auto safety=newSnapshotDirectory(world,safetyId);
        // Preserve every existing generation, even damaged ones, before changing anything.
        for (const auto& path:generationPaths(world))
            if (fs::exists(path)) fs::copy_file(path,safety/path.filename());
        if (hasPrevious) savePersistentWorld(safety/"snapshot.mtw",identity,previous);
        const auto staged=storageSibling(world,(".restore-"+std::string(safetyId)).c_str());
        fs::copy_file(snapshot,staged);
        PersistentWorld check;
        if (readPersistentWorld(staged,identity,check)!=WorldStorageStatus::Valid)
            throw std::runtime_error("Staged restore failed verification");
#ifdef _WIN32
        if (!MoveFileExW(staged.c_str(),world.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot atomically replace world; original generations archived");
#else
        fs::rename(staged,world);
#endif
        // Previous sidecars have been archived; do not allow stale staged state to
        // become a future recovery candidate. An interruption leaves safe older copies.
        for (const auto& path:generationPaths(world))
            if (path!=world) fs::remove(path);
    }
}
