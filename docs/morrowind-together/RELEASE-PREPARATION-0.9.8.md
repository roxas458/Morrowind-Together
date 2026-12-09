# Morrowind Together 0.9.8 — Windows local-test candidate

**Not the public 1.0 release.** This package is a Windows x64 development candidate. The client currently connects only to 127.0.0.1. Playing between separate computers, LAN/WAN access, a server browser, and full native quest/gameplay synchronization are not supported or validated by this package.

## Requirements

- Windows x64, Microsoft Visual C++ x64 runtime, an OpenGL-capable driver.
- Your own legally obtained Morrowind data (and Tribunal/Bloodmoon if used). No commercial game assets are included.
- A working OpenMW configuration for those data files, and Python 3 for the local server-profile utility.
- Both clients and the server must come from this same exact package: protocol 49 and the build commit are checked during connection. Use identical enabled plugins, versions and load order.

## First local test

1. Extract the complete ZIP into a new writable directory. Do not copy it over your existing OpenMW or TES3MP installation. Back up your OpenMW configuration and character saves.
2. Configure OpenMW using your original data. Use an existing working OpenMW configuration, or the upstream installation guide at https://openmw.readthedocs.io/en/latest/manuals/installation/index.html. This package has no OpenMW Launcher or wizard. Keep the existing data paths and fallback archive settings; do not copy someone else's game data.
3. In a terminal opened in the package directory, generate the server profile from the actual enabled content files, in their client load order. Example for the three official masters (adjust the paths):
   ```powershell
   py -3 prepare_local.py "C:\Games\Morrowind\Data Files\Morrowind.esm" "C:\Games\Morrowind\Data Files\Tribunal.esm" "C:\Games\Morrowind\Data Files\Bloodmoon.esm"
   ```
   Omit files you do not own or enable. Include any enabled plugins in the same order. The utility calculates CRC32 and writes a local manifest, Lua requirement callback, server config and start-server.cmd. It never copies content or overwrites an existing profile. For a different content list use --profile NEW_NAME and a matching OpenMW configuration.
4. Run local-profile/start-server.cmd. Wait for MT_LOCAL_SERVER_READY and the network-loop startup message. Keep the server on loopback; the master server is disabled.
5. Run start-client.cmd PlayerOne from the package directory. The client uses its normal OpenMW config lookup. For a dedicated config directory, run the executable with --replace=config --config "PATH_TO_CONFIG_DIRECTORY" --resources resources --mt-session-port 25565 --mt-player-name PlayerOne and set OSG_LIBRARY_PATH to the packaged osgPlugins-3.6.5 directory. Use separate config/user-data directories and distinct player names if testing two clients, to avoid concurrent writes to the same personal save/settings. Start or load a game from the menu, not with automated skip-menu/save arguments.
6. Open the in-game console and use /mt status, /mt players and /mt help. Wait for Session Ready before testing supported cooperative interactions.
7. Disconnect with /mt disconnect and stop the interactive server normally (Enter in its console). Back up the entire profile after shutdown, including .mtw and .bak files. Personal character saves are separate.

## Safety and compatibility

- No arbitrary remote scripts, automatic full quest progression, full shared inventories, trading, complete combat or DLC playthrough are certified. Shared world storage does not replace native character saves.
- Save format MTWORLD1 v2. Recovery uses the primary, backup and verified staged generations; storage is not a power-loss durability guarantee. Do not run two server instances against one save path. A changed content profile should use a new save identity and directory.
- Never mix clients from different builds. Protocol 48 clients are incompatible.
- Do not expose this development server to the internet. It is not a production dedicated server.

## Build and verification

The ZIP is assembled from the project's Release build and runtime dependencies. It includes upstream license and author files, vcpkg dependency notices, version/source metadata and a separate SHA256 file. Compare the SHA256 using Get-FileHash before testing. The workflow tests the extracted archive and keeps diagnostics separate. CI artifacts are development candidates, not a public release or a signed installer. The archive's exact source is the commit in MT-BUILD.json; source repository: https://github.com/roxas458/Morrowind-Together ; OpenMW upstream: https://gitlab.com/OpenMW/openmw ; TES3MP/CrabNet source: https://github.com/TES3MP/CrabNet/tree/19e66190e83f53bcdcbcd6513238ed2e54878a21 . Review third-party redistribution notices and corresponding source obligations before public binary publication.

When reporting a problem, include MT-BUILD.json, exact steps, server/client logs and the matching content list. Remove personal paths and other private information from logs before sharing. Do not upload commercial data or personal saves publicly.
