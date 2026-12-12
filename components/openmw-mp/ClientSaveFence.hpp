#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace mwmp
{
    // Diagnostic journal, not automatic native escrow recovery. One writer
    // per user-data directory; never clear a marker inherited after a crash.
    class ClientSaveFence
    {
        std::filesystem::path mPath;
        bool mTouched = false;
        static constexpr std::uintmax_t maxJournalBytes = 1024 * 1024;

    public:
        explicit ClientSaveFence(std::filesystem::path path) : mPath(std::move(path)) {}
        bool blocked() const noexcept
        {
            std::error_code ec;
            const auto present = std::filesystem::exists(mPath, ec);
            return present || static_cast<bool>(ec);
        }

        // Encode arbitrary mod IDs and paths without introducing record separators.
        static std::string hex(std::string_view value)
        {
            constexpr char digits[] = "0123456789abcdef";
            std::string result;
            result.reserve(value.size() * 2);
            for (unsigned char ch : value)
            {
                result += digits[ch >> 4];
                result += digits[ch & 15];
            }
            return result;
        }

        bool record(std::uint64_t origin, std::uint32_t sequence, std::uint64_t revision,
            std::string_view details = {}) noexcept
        {
            try
            {
                if (!origin || !sequence || !revision || (!mTouched && blocked())
                    || details.size() > maxJournalBytes / 2) return false;
                std::ostringstream line;
                line.imbue(std::locale::classic());
                line << (details.empty() ? "MT1 " : "MT2 ") << origin << ' ' << sequence << ' ' << revision;
                if (!details.empty()) line << ' ' << hex(details);
                line << '\n';
                const auto bytes = line.str();
                if (!mPath.parent_path().empty()) std::filesystem::create_directories(mPath.parent_path());
                std::error_code ec;
                const bool present = std::filesystem::exists(mPath, ec);
                if (ec || (present && !mTouched)) return false;
                const auto size = present ? std::filesystem::file_size(mPath, ec) : 0;
                if (ec || size > maxJournalBytes || bytes.size() > maxJournalBytes - size) return false;
                std::ofstream out(mPath, std::ios::app | std::ios::binary);
                if (!out) return false;
                mTouched = true;
                out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                out.flush(); out.close();
                return static_cast<bool>(out) && blocked();
            }
            catch (...) { return false; }
        }

        // Retain a diagnostic copy linked to the exact native file contents
        // before clearing the live fence. FNV-1a is a non-cryptographic identity
        // check, not authentication. Old checkpoints are never overwritten.
        bool checkpointSaved(const std::filesystem::path& save) noexcept
        {
            if (!mTouched) return !blocked();
            try
            {
                std::ifstream native(save, std::ios::binary);
                if (!native) return false;
                std::uint64_t hash = 14695981039346656037ull, size = 0;
                char buffer[8192];
                while (native)
                {
                    native.read(buffer, sizeof(buffer));
                    const auto n = native.gcount();
                    for (std::streamsize i = 0; i < n; ++i)
                    {
                        hash ^= static_cast<unsigned char>(buffer[i]);
                        hash *= 1099511628211ull;
                    }
                    size += static_cast<std::uint64_t>(n);
                }
                if (!native.eof() || native.bad() || !size) return false;
                if (std::filesystem::file_size(mPath) > maxJournalBytes) return false;
                std::ifstream journal(mPath, std::ios::binary);
                if (!journal) return false;
                for (unsigned i = 0; i < 1024; ++i)
                {
                    auto archive = save;
                    archive += ".mt-checkpoint." + std::to_string(i);
                    if (std::filesystem::exists(archive)) continue;
                    std::ofstream out(archive, std::ios::binary | std::ios::trunc);
                    if (!out) return false;
                    out.imbue(std::locale::classic());
                    out << "MT-CHECKPOINT1 " << size << ' ' << hash << '\n' << journal.rdbuf();
                    out.flush(); out.close();
                    if (!out || journal.bad()) return false;
                    journal.close();
                    return checkpointSaved();
                }
            }
            catch (...) { return false; }
            return false;
        }

        // Legacy filesystem-test helper. Runtime uses the path-taking overload.
        bool checkpointSaved() noexcept
        {
            if (!mTouched) return !blocked();
            std::error_code ec;
            std::filesystem::remove(mPath, ec);
            if (ec || blocked()) return false;
            mTouched = false;
            return true;
        }
    };
}
