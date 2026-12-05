# Morrowind Together 0.1.0 — Foundation

Status: migration preparation, not a playable release.

## Baselines

- Original TES3MP: branch `0.8.1`, commit `49be5b6405d6ab427e06ed350cf76c715a1f3bdd` (OpenMW 0.47.0).
- Target: official OpenMW tag `openmw-0.51.0`, https://github.com/OpenMW/openmw/releases/tag/openmw-0.51.0.
- First validation platform: Windows x64, C++20, Qt 6, CMake >= 3.16 (upstream minimum).
- Do not use TES3MP vNext. Preserve original attribution, GPLv3 and additional permitted terms.

The original 0.8.1 branch remains unchanged. The new development branch contains the migration work. Do not change the engine version macros before actually integrating and building the target engine.

## Source boundaries

- `apps/openmw/`: client integration, including TES3MP changes to engine subsystems.
- `apps/openmw-mp/`: dedicated server, Lua bindings, packet processors.
- `components/openmw-mp/`: shared network protocol and utilities.
- `files/tes3mp/`: client/server resources.
- `CMakeLists.txt` and app CMake files: dependency and target definitions (RakNet, client, server, browser).
- TES3MP CoreScripts: separate upstream repository; pin a compatible revision before integration testing.

## Reproducible migration inventory

From a local clone (PowerShell or Git Bash):
```
git remote add openmw https://github.com/OpenMW/openmw.git
git fetch --no-tags openmw refs/tags/openmw-0.51.0:refs/tags/openmw-0.51.0
python tools/morrowind-together/migration_inventory.py 49be5b6405d6ab427e06ed350cf76c715a1f3bdd openmw-0.51.0
```
On Windows, use `py -3` if `python` is unavailable. If the remote already exists, verify its URL instead of adding it again. The script requires shared Git ancestry, and never modifies a checkout. Its intersection of changed paths is a review queue, not proof of actual merge conflicts.

## Migration gates

1. Confirm common ancestry and inventory upstream/fork changes. Record the target commit SHA.
2. Build the unmodified OpenMW target on Windows x64 using its documented dependencies. Preserve its build configuration.
3. Bring in isolated shared protocol and server targets, including RakNet and Lua support, then resolve API/build differences.
4. Reintegrate client network hooks into current world, mechanics, input, UI, scripting and resource interfaces in small reviewable commits.
5. Build client and server; test protocol versions, connect/disconnect and two local clients with matching legal game data and content manifests.
6. Validate movement, cell transitions, NPC ownership and state, quest/dialogue synchronization, persistence and reconnect before calling the fork playable.
7. Test upstream OpenMW Lua and mod compatibility separately from legacy server-side Lua. Do not claim compatibility without evidence.

Future stable upstream tags should be pinned and evaluated in separate integration branches, with the same build and multiplayer regression gates. Do not automatically merge pre-releases. No original Morrowind assets are distributed.

## Current limitations

No engine migration, build, runtime test or release artifact has been completed in this foundation change. The existing engine remains 0.47.0.
