#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include <filesystem>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <chrono>
#include <iostream>

namespace mwmp
{
    // OS-held lock, released on process exit even after a crash. Keep the lock file
    // itself to avoid unlink/recreate races. All native persistent server starts use it.
    class WorldFileLock
    {
#ifdef _WIN32
        HANDLE handle = INVALID_HANDLE_VALUE;
#else
        int handle = -1;
#endif
    public:
        explicit WorldFileLock(const std::filesystem::path& world)
        {
            if (world.empty()) return;
            if (!world.parent_path().empty()) std::filesystem::create_directories(world.parent_path());
            auto path = std::filesystem::weakly_canonical(world);
            path += ".lock";
#ifdef _WIN32
            handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle == INVALID_HANDLE_VALUE)
                throw std::runtime_error("Cannot acquire exclusive world lock (another server or access error)");
#else
            handle = ::open(path.c_str(), O_CREAT | O_RDWR, 0600);
            if (handle < 0 || flock(handle, LOCK_EX | LOCK_NB) != 0)
            {
                if (handle >= 0) ::close(handle);
                handle = -1;
                throw std::runtime_error("Cannot acquire exclusive world lock (another server or access error)");
            }
#endif
        }
        ~WorldFileLock()
        {
#ifdef _WIN32
            if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
#else
            if (handle >= 0) ::close(handle);
#endif
        }
        WorldFileLock(const WorldFileLock&) = delete;
        WorldFileLock& operator=(const WorldFileLock&) = delete;
    };

    // Only the launcher-owned stdin pipe is used for control. No remote admin socket.
    class ManagedInput
    {
        std::string partial;
        bool discard = false;
        using Clock = std::chrono::steady_clock;
        Clock::time_point nextPoll{};
    public:
        explicit ManagedInput()
        {
#ifdef _WIN32
            if (GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_PIPE)
                throw std::runtime_error("Managed server requires a launcher stdin pipe");
#else
            if (isatty(STDIN_FILENO)) throw std::runtime_error("Managed server requires a launcher stdin pipe");
#endif
        }
        bool stopRequested()
        {
            const auto now = Clock::now();
            if (now < nextPoll) return false;
            nextPoll = now + std::chrono::milliseconds(50);
            char buffer[128];
#ifdef _WIN32
            const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
            DWORD available = 0, count = 0;
            // EOF or lost launcher => graceful exit through the normal save path.
            if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) return true;
            if (!available) return false;
            if (!ReadFile(input, buffer, (std::min)(available, static_cast<DWORD>(sizeof(buffer))), &count, nullptr)
                || count == 0) return true;
#else
            pollfd p{STDIN_FILENO, POLLIN, 0};
            const int result = poll(&p, 1, 0);
            if (result <= 0) return false;
            if (!(p.revents & POLLIN)) return (p.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0;
            const auto count = ::read(STDIN_FILENO, buffer, sizeof(buffer));
            if (count <= 0) return true;
#endif
            for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i)
            {
                const char c = buffer[i];
                if (c == '\n')
                {
                    if (!discard && (partial == "STOP" || partial == "STOP\r")) return true;
                    partial.clear();
                    discard = false;
                }
                else if (!discard)
                {
                    if (partial.size() >= 16) { partial.clear(); discard = true; }
                    else partial += c;
                }
            }
            return false;
        }
    };
}
