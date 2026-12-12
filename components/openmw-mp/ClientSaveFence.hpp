#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace mwmp
{
    // Conservative crash fence, not automatic native escrow recovery. A process
    // must not submit an inventory-changing packet before recording its receipt ID.
    // The marker survives disconnects and is removed only after a native save commit.
    // One multiplayer writer per user-data directory.
    class ClientSaveFence
    {
        std::filesystem::path mPath;
        bool mTouched = false;
    public:
        explicit ClientSaveFence(std::filesystem::path path) : mPath(std::move(path)) {}
        bool blocked() const noexcept
        {
            std::error_code ec;
            const auto present = std::filesystem::exists(mPath, ec);
            return present || static_cast<bool>(ec);
        }
        bool record(std::uint64_t origin, std::uint32_t sequence, std::uint64_t revision) noexcept
        {
            try
            {
                if (!origin || !sequence || !revision || (!mTouched && blocked())) return false;
                mTouched = true;
                if (!mPath.parent_path().empty()) std::filesystem::create_directories(mPath.parent_path());
                std::error_code ec;
                if (std::filesystem::exists(mPath, ec) && std::filesystem::file_size(mPath) >= 1024 * 1024)
                    return false;
                if (ec) return false;
                std::ofstream out(mPath, std::ios::app | std::ios::binary);
                if (!out) return false;
                out << "MT1 " << origin << ' ' << sequence << ' ' << revision << '\n';
                out.flush(); out.close();
                return static_cast<bool>(out) && blocked();
            }
            catch (...) { return false; }
        }
        bool checkpointSaved() noexcept
        {
            // Never remove a marker inherited from a crashed process.
            if (!mTouched) return !blocked();
            std::error_code ec;
            std::filesystem::remove(mPath, ec);
            if (ec || blocked()) return false;
            mTouched = false;
            return true;
        }
    };
}
