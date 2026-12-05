# 0.2.0 Engine Migration — source integration checkpoint

Status: partial migration; multiplayer is not buildable or playable yet.

## Pinned source history

- Official OpenMW 0.51.0: `f4bec41444214a7903bebd178389ca22ca13f646`.
- Original TES3MP 0.8.1: `49be5b6405d6ab427e06ed350cf76c715a1f3bdd`.
- Foundation: `e195365d9b2fab1ea11c1c8b9ce94dac9f243a47`.
- Common ancestor: `7be09078b4342dffd4bba47f3ef9cad413eafba3`.
- Source integration merge: `232610f384152aa5839f95445a830359c022e3ce`, with Foundation and the official target as parents.

The integration uses the official 0.51.0 engine tree, not the TES3MP vNext project. The upstream CMake files and engine implementation remain intact. The original TES3MP networking source and resources are staged in their original paths:

- `apps/openmw/mwmp`: client network layer.
- `apps/openmw-mp`: server and server-side Lua integration.
- `components/openmw-mp`: shared protocol and state.
- `apps/browser`, `apps/master`: discovery services.
- `files/tes3mp`, `files/tes3mp-browser.desktop`: legacy resources.
- `cmake/FindRakNet.cmake`: original dependency finder.

OpenMW's LICENSE remains intact; TES3MP's original LICENSE-TES3MP, credits and changelog are retained. The source branch `0.8.1` and Foundation branch `morrowind-together` remain unchanged.

## Remaining integration work

The root and client CMake files still build upstream OpenMW, not TES3MP. The legacy server CMake explicitly requests C++17 and depends on RakNet and legacy component build wiring; upstream uses C++20 and Qt 6. Do not enable the legacy targets wholesale or advertise network support yet.

1. Reproduce upstream 0.51.0 Windows x64 build with its documented dependencies.
2. Inventory shared protocol includes and restore RakNet as an opt-in dependency; adapt shared component sources to current engine types.
3. Restore the dedicated server CMake target against the new component library and verify server-side Lua behavior.
4. Port engine-side client hooks from the original history into current OpenMW interfaces; preserve newer engine functionality.
5. Restore client networking target, packaging and resources; build and test both executables.
6. Verify two-client connection and disconnect before advancing to feature-specific network validation.

Build and runtime testing have not been performed. No binaries are published. A normal upstream OpenMW binary is not a multiplayer release. Future stable OpenMW versions must be pinned and validated separately.
