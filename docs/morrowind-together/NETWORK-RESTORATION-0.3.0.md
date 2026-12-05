# 0.3.0 Network Restoration — transport checkpoint

The official OpenMW 0.51.0 tree remains the engine baseline. This change restores a small, isolated build target around the original TES3MP BasePacket implementation. It does not yet restore gameplay networking or the dedicated server.

## Changes
- Modernized RakNet discovery with an imported target, explicit root hints and platform link dependencies.
- Added an opt-in C++20 transport target, default OFF in the full OpenMW build.
- Added a standalone CMake entry point and CTest packet header round-trip test using the real RakNet BitStream.
- Initialized previously uninitialized packet stream pointers and validity, and guarded missing streams/peers before sending or reading.
- Restored the original LuaBridge and PicoSHA2 dependency trees for later server integration.

## Test instructions
Install a compatible RakNet build (original TES3MP dependency; do not substitute a different wire protocol). From the repository root:

```
cmake -S tools/morrowind-together/transport -B build/mt-transport -DRakNet_ROOT=/path/to/raknet
cmake --build build/mt-transport --config Release
ctest --test-dir build/mt-transport -C Release --output-on-failure
```

For the full engine configure step, `-DBUILD_MORROWIND_TOGETHER_TRANSPORT=ON` opts into this same target. Use MSVC Release unless a matching debug RakNet library is available. The test only checks packet header serialization and unconfigured-state handling; no real client connection is tested.

## Next integration blockers
Legacy headers use components/esm/ paths for Morrowind records that moved to components/esm3/ in 0.51.0. Several underlying record types and APIs changed; these require actual source adaptation rather than a blanket path replacement. Server configuration, settings, filesystem and Lua APIs must be ported before enabling the legacy server target. Client engine hooks and packet processors are not wired into OpenMW. Do not label this an installable multiplayer build.

Build status: not yet validated with a real RakNet installation. No release binary is produced by this checkpoint.
