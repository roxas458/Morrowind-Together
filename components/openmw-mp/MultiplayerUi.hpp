#pragma once
#include <string_view>

namespace mwmp
{
    enum class SessionUiState { Offline, WaitingForPresence, WaitingForWorld, Ready };
    inline constexpr SessionUiState sessionUiState(bool connected, bool presence, bool replay)
    {
        if (!connected) return SessionUiState::Offline;
        if (!presence) return SessionUiState::WaitingForPresence;
        return replay ? SessionUiState::Ready : SessionUiState::WaitingForWorld;
    }
    inline constexpr std::string_view sessionUiText(SessionUiState state)
    {
        switch (state)
        {
            case SessionUiState::Offline: return "Offline - use /mt reconnect";
            case SessionUiState::WaitingForPresence: return "Connected - load a game and wait for player admission";
            case SessionUiState::WaitingForWorld: return "Synchronizing shared world";
            case SessionUiState::Ready: return "Shared world received - cooperative session ready";
        }
        return "Unknown session state";
    }
    inline constexpr std::string_view connectionErrorText(int code)
    {
        switch (code)
        {
            case 0: return "Handshake sent";
            case 1: return "Invalid connection settings or no previous destination";
            case 2: return "Could not initialize network transport";
            case 3: return "Could not start connection attempt";
            case 4: return "Connection rejected or lost; check server and matching build";
            case 5: return "Could not send content manifest";
            case 6: return "Content manifest rejected or invalid; check plugin order and files";
            case 7: return "Handshake invalid or could not be sent";
            case 8: return "Content or handshake timed out; check server";
            case 9: return "Transport timed out after retry; check server address and network";
            default: return "Unknown connection error";
        }
    }
    inline constexpr bool multiplayerUiSelfTest()
    {
        return sessionUiState(false, true, true) == SessionUiState::Offline
            && sessionUiState(true, false, false) == SessionUiState::WaitingForPresence
            && sessionUiState(true, false, true) == SessionUiState::WaitingForPresence
            && sessionUiState(true, true, false) == SessionUiState::WaitingForWorld
            && sessionUiState(true, true, true) == SessionUiState::Ready
            && connectionErrorText(6) != connectionErrorText(8)
            && !sessionUiText(SessionUiState::Ready).empty();
    }
}
