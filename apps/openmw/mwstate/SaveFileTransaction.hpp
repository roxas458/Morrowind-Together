#pragma once
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <istream>

namespace MWState
{
    inline std::filesystem::path saveSibling(std::filesystem::path path, const char* suffix)
    {
        path += suffix;
        return path;
    }

    // A deleted slot may still have backups, interrupted stages or checkpoint
    // evidence. Never give a new character slot the same basename.
    inline bool saveArtifactsExist(const std::filesystem::path& path)
    {
        namespace fs = std::filesystem;
        if (fs::exists(path)) return true;
        if (!fs::is_directory(path.parent_path())) return false;
        auto prefix = path.filename();
        prefix += ".";
        for (const auto& entry : fs::directory_iterator(path.parent_path()))
            if (entry.path().filename().native().starts_with(prefix.native())) return true;
        return false;
    }

    // Never reuse an interrupted stage. Keep it available for explicit recovery.
    inline std::filesystem::path unusedSaveStage(const std::filesystem::path& path)
    {
        for (unsigned i = 0; i < 1024; ++i)
        {
            auto stage = saveSibling(path, ".tmp");
            if (i) stage += "." + std::to_string(i);
            if (!std::filesystem::exists(stage)) return stage;
        }
        throw std::runtime_error("Too many interrupted save stages");
    }

    // One writer per character directory. Both replacements stay on the same
    // filesystem. Closing and re-reading the stage catches stream/format
    // failures before replacing the existing .omwsave. No delete-first rename.
    template<class Validate>
    void commitSaveFile(const std::filesystem::path& path, std::istream& source, Validate&& validate)
    {
        namespace fs = std::filesystem;
        const auto stage = unusedSaveStage(path);
        {
            std::ofstream out(stage, std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("Cannot open save stage");
            out << source.rdbuf();
            out.flush(); out.close();
            if (!out || source.bad()) throw std::runtime_error("Cannot write save stage");
        }
        validate(stage);
        if (fs::exists(path))
        {
            // Do not rotate a corrupt primary over the last good backup.
            validate(path);
            const auto backup = saveSibling(path, ".bak");
            const auto backupStage = unusedSaveStage(backup);
            fs::copy_file(path, backupStage);
            validate(backupStage);
            fs::rename(backupStage, backup);
        }
        fs::rename(stage, path);
    }
}
