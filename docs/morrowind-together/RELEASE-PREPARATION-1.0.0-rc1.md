# Community testing checklist — 1.0.0 RC1

## Maintainer: manual validation and publishing

The current historical default branch 0.8.1 does not contain this workflow. To make the manual Run workflow control available, configure the RC1 branch as the default in repository Settings, or explicitly install a manual workflow entry point on the default branch. Do not enable push triggers.

In Actions, select the Community Testing Prerelease workflow and the prerelease-1.0.0-rc1 branch. Leave both checkboxes off for build-only validation. After reviewing upstream and dependency source/license redistribution obligations, explicitly enable both publish_prerelease and redistribution_reviewed to run validation and publish the pre-release upon success. The separate publish job verifies the candidate's commit, protocol, file hashes and version before creating a unique tag and release. It does not replace existing tags/releases. If tagging succeeds but publication fails, inspect the existing tag before a retry.

The uploaded Actions artifact is directly extractable once. The optional GitHub Releases job creates a standalone ZIP and SHA256 sidecar. Share the actual release URL only after successful publication. GitHub Actions permission restrictions can prevent publishing; in that case publish the verified candidate manually after reviewing the same obligations.

Before inviting testers, run the manual Windows validation workflow from the RC1 branch. Do not distribute an older successful build as RC1. Use a clean test install and a fresh world. All peers must use the exact same build. Check the release notes in docs/MT-RELEASE-NOTES.md.

Report the build commit, Windows version, host/guest, enabled mod list, reproduction steps and relevant redacted logs. Check connections/reconnections, movement and animation, NPCs, combat, inventory, dialogue, quests, time/weather, cell transitions, server stop/restart and backup/restore. Real multiplayer support remains experimental.

# Morrowind Together 1.0.0-rc1 — Windows Release Candidate

**Not the public 1.0 release.** This package is a Windows x64 release candidate for private testing. The client supports an explicit numeric IPv4 address for trusted private LAN/VPN tests, defaulting to 127.0.0.1. Actual Radmin VPN testing on two computers remains necessary. Public internet hosting, DNS/IPv6, public server discovery, and full native quest/gameplay synchronization are not certified.

## Requirements

- Windows x64, Microsoft Visual C++ x64 runtime, an OpenGL-capable driver.
- Your own legally obtained Morrowind data (and Tribunal/Bloodmoon if used). No commercial game assets are included.
- An existing or newly configured OpenMW content profile. Python 3 is optional for legacy command-line utilities and required only on the machine running the optional private registry.
- Both clients and the server must come from this same exact package: protocol 49 and the build commit are checked during connection. Use identical enabled plugins, versions and load order.

## Private server browser and registry

Open Multiplayer, then Browse Servers. Refresh sends bounded queries to the entered IPv4 and port, loopback and LAN broadcast addresses. A host created with the discovery checkbox enabled responds on UDP game port + 1 (default 25566), if reachable. The browser shows only servers that respond. Select a compatible server, then Join Game. Direct Connect remains available. Broadcast delivery depends on the network and adapter; a private registry is the reliable discovery mechanism for multiple trusted endpoints, subject to normal network reachability.

For a shared private registry, one trusted administrator starts the bundled Python script:
```powershell
py -3 tools/mt_master.py --bind 127.0.0.1 --port 25561
```
For a private VPN, use the administrator's own VPN IPv4 instead of 127.0.0.1. On both host and guest enter that IPv4 and registry port in the launcher; enable discovery before starting the host. A server registers every three seconds; stale entries expire after 12 seconds. The registry does not relay game traffic. No official TES3MP master is used. Restrict access to your trusted private network; the registry is unauthenticated and is not suitable for public exposure. The registry administrator needs Python 3, not ordinary players. For the browser, UDP game port + 1 must be reachable in addition to the normal game port. If this port is unavailable, the server logs the discovery error and Direct Connect continues to work.

The compatibility column checks exact build, game protocol and the SHA256 identity of the ordered CRC32 manifest. It is not proof of full gameplay compatibility or authentication. Servers started without a matching content identity may be listed but cannot be selected as compatible. The main game still checks actual files when connecting. Existing profiles are preserved.

## Multiplayer interface

The existing launcher toolbar contains Multiplayer. The redesigned dialog has Join, Host, Mods, Saves, Logs and Network tabs.

- Join: enter your friend's IPv4/port and player name, browse private servers, or choose Use this PC for local testing.
- Host: select/create a world, choose a local adapter address, set capacity/name/port, start the server, wait for Running and choose Join My Server. Copy connection address to share with a trusted friend. For LAN/VPN, choose the correct adapter (not loopback for a remote friend).
- Mods: active load order, compare required files and return to existing Data Files controls. Saves: select a world on Host first, stop the server, then refresh dated backup files and use Back up world / Restore backup. Logs: view or export recent output. Network: optional private registry.
- Choose English or Russian in the header. Reopen Multiplayer to apply; restart the launcher for its toolbar. The engine's raw diagnostics and upstream OpenMW localization are unchanged.

Server browser filters do not change actual connection checks. A compatible build/profile is not proof of gameplay compatibility. Only private LAN/VPN use is supported.

## Server profiles and shared world backups

- Select the desired OpenMW Data Files profile before opening Multiplayer. In Host a private server, choose New world and a name to create an independent named server profile. Start it once to initialize world.mtw.
- Select an existing named world from Server profile. Its host settings and bound content-profile label are displayed. Save profile settings changes its name/endpoint/capacity without changing its world identity. The current content must match its original manifest exactly before hosting; manually switch Data Files or create a different world.
- Legacy / automatic world preserves the previous content+address+port selection; use the original endpoint and content to open old saves. No old worlds are silently copied or changed.
- Stop & Save and wait for Stopped — world saved before selecting Back up world or Restore backup. Backups are stored under that profile's backups/<id>/snapshot.mtw. Restore selects a dated snapshot, verifies it and archives the current generations in a new directory first.
- Only shared MTWORLD1 world state is backed up; independently preserve player/client saves, server script data and other configuration as needed. Do not mix older binaries with the new native lock. Never delete .lock during operation. No automatic backup schedule or deletion is enabled.

## Multiplayer Mod Manager

1. Open Data Files and create or clone an OpenMW content profile for cooperative play. Enable the game masters, expansions and any intended plugins in the required order. Use the existing OpenMW controls, not a separate multiplayer load list.
2. Open Multiplayer and choose Multiplayer Mod Manager to view enabled files and their CRC32. Export local manifest to share just ordered filenames/checksums with your trusted friend; do not share commercial assets.
3. Enter the host IP and port in Multiplayer, then Check live server in Mod Manager, or select a row in Browse Servers and choose Inspect server mods. The host needs private discovery enabled. Missing/not enabled files, extras, wrong order and different checksums are shown individually.
4. If necessary, close the manager and choose Edit mods / profiles in Data Files; select or clone a matching profile and fix the enabled list. Reopen Multiplayer and check again. Stop your managed host before changing its profile. Import host manifest is an offline comparison if live discovery is not available.
5. Join Game performs another live check. Known enforced content mismatches or different builds block the attempt. When discovery is unavailable or enforcement disabled, confirm explicitly to use Direct Connect and native game checks instead.

Identical filenames, CRC32 and order are not proof that all mods work in cooperative play. Assets, BSA archives, Lua scripts and gameplay effects are not comprehensively verified. No mods are automatically downloaded or installed. Use only a trusted private network.

## Integrated server management

The main launcher must remain running during hosting. Reopen Multiplayer to inspect the server or stop it. Closing the multiplayer dialog is safe; closing the main launcher requests a clean stop before exit. Restart preserves the current content/endpoint and process settings, and proceeds only after a successful shutdown marker. Do not change the enabled game content while hosting. The in-memory log retains the latest 300 bounded lines and can be exported via Export server log. The lock is used by new native servers only; never run earlier versions against the same save. A persistent .lock file is normal. Do not delete it while hosting.

## Graphical setup (recommended)

1. Extract the archive into a new writable directory and run `openmw-launcher.exe`. If this is your first setup, use the included installation wizard and select your existing Morrowind installation. The existing OpenMW graphics, audio, data-files and profile controls are retained. The navmesh tool is not included in this candidate.
2. On Data Files select the original game and any installed expansions, with identical content and load order on both computers. Back up your original OpenMW settings and use disposable character saves for tests.
3. On the host, open **Multiplayer** and set a server name, host adapter IPv4, host UDP port and maximum player count. Click Create / Start Server. The launcher computes CRC32 and reuses a matching content/endpoint profile.
4. Wait for Running, then click Join My Server. On the guest select matching content, enter a distinct player name and the host IPv4/port or use Browse Servers. The guest does not need to start a server.
5. Start or load a game from the menu. Use /mt status and /mt players to confirm the session. Use private trusted LAN/VPN only; no client password is implemented. Do not expose the server to the internet.
6. Stop the server normally and back up the entire mt-host-* profile, including world.mtw and its backups. Use Stop & Save in Multiplayer and wait for Stopped — world saved. Do not launch older server binaries against this world.

The **Play offline** button starts the packaged game without multiplayer options. Name/address/port are saved locally in mt-launcher.ini. No commercial content is copied. The launcher uses existing OpenMW configuration locations, not a fully isolated per-install configuration. English UI is the default for the new controls. First-time setup and real two-PC play need manual verification.

## First local test (legacy command-line method)

1. Extract the complete ZIP into a new writable directory. Do not copy it over your existing OpenMW or TES3MP installation. Back up your OpenMW configuration and character saves.
2. Configure OpenMW using your original data. Use an existing working OpenMW configuration, or the upstream installation guide at https://openmw.readthedocs.io/en/latest/manuals/installation/index.html. This package includes the original OpenMW launcher, installation wizard and INI importer. Keep the existing data paths and fallback archive settings; do not copy someone else's game data.
3. In a terminal opened in the package directory, generate the server profile from the actual enabled content files, in their client load order. Example for the three official masters (adjust the paths):
   ```powershell
   py -3 tools/prepare_local.py "C:\Games\Morrowind\Data Files\Morrowind.esm" "C:\Games\Morrowind\Data Files\Tribunal.esm" "C:\Games\Morrowind\Data Files\Bloodmoon.esm"
   ```
   Omit files you do not own or enable. Include any enabled plugins in the same order. The utility calculates CRC32 and writes a local manifest, Lua requirement callback, server config and start-server.cmd. It never copies content or overwrites an existing profile. For a different content list use --profile NEW_NAME and a matching OpenMW configuration.
4. Run local-profile/start-server.cmd. Wait for MT_LOCAL_SERVER_READY and the network-loop startup message. For a same-computer test keep the server on loopback. The master server is disabled.
5. Run tools/start-client.cmd PlayerOne from the package directory. The client uses its normal OpenMW config lookup. For a dedicated config directory, run the executable with --replace=config --config "PATH_TO_CONFIG_DIRECTORY" --resources resources --mt-session-port 25565 --mt-player-name PlayerOne and set OSG_LIBRARY_PATH to the packaged osgPlugins-3.6.5 directory. Use separate config/user-data directories and distinct player names if testing two clients, to avoid concurrent writes to the same personal save/settings. Start or load a game from the menu, not with automated skip-menu/save arguments.
6. Open the in-game console and use /mt status, /mt players and /mt help. Wait for Session Ready before testing supported cooperative interactions.
7. Disconnect with /mt disconnect and stop the interactive server normally (Enter in its console). Back up the entire profile after shutdown, including .mtw and .bak files. Personal character saves are separate.

## Two-computer LAN / Radmin VPN test

1. Install the exact same 1.0.0-rc1 candidate build on both computers, and use the same ordered content and game data checksums. Use a private VPN network shared only with the intended test participant. Do not expose the test server on a public network.
2. The host generates a new server profile with the host's own LAN/VPN IPv4 address, using the content-file command above plus `--bind-address HOST_IPV4 --profile lan-profile`. Replace HOST_IPV4 with the actual address shown on the host's network adapter. This binds the server to that single address, not all interfaces. Do not use 0.0.0.0.
3. Start `lan-profile/start-server.cmd` on the host. If a Windows Firewall permission is necessary, restrict it to the trusted private network and intended server/port (UDP 25565); never disable the firewall or open the server to the internet.
4. Both players start their clients with that same host IPv4. From the extracted directory, use `tools/start-client.cmd HostPlayer HOST_IPV4` on the host and `tools/start-client.cmd GuestPlayer HOST_IPV4` on the guest. For a custom port/config use `tes3mp.exe --mt-server-address HOST_IPV4 --mt-session-port 25565 --mt-player-name GuestPlayer` with the usual OpenMW config and resources. The host's client must also target the selected adapter, not loopback. Leave server address blank only for a loopback test.
5. The host can share the generated manifest.json (filenames and CRC32 values only). On the guest PC, run `py -3 tools/verify_profile.py PATH_TO_MANIFEST PATH_TO_FIRST_MASTER PATH_TO_SECOND_MASTER ...` with the actual enabled local files in load order. This offline check detects missing files, different names/order and different checksums; it does not read or modify the OpenMW configuration, or prove that both clients actually enable the supplied list. A successful result prints MT_CONTENT_PROFILE_OK. Do not copy game assets to resolve mismatches; use your own installed game files.
6. Load a game from the menu and check `/mt status` and `/mt players`. Reconnect with `/mt reconnect` to the last successful endpoint. Report delays, cell transitions, duplicated objects, and disconnects with logs.

The development server has no configurable client password in this build. Keep it strictly within a trusted private VPN/LAN; the VPN is not a substitute for application-level authentication. Never forward the port on your router. The server uses existing content and build validation, not strong participant authentication.

## Safety and compatibility

- No arbitrary remote scripts, automatic full quest progression, full shared inventories, trading, complete combat or DLC playthrough are certified. Shared world storage does not replace native character saves.
- Save format MTWORLD1 v2. Recovery uses the primary, backup and verified staged generations; storage is not a power-loss durability guarantee. Do not run two server instances against one save path. A changed content profile should use a new save identity and directory.
- Never mix clients from different builds. Protocol 48 clients are incompatible.
- Do not expose this development server to the internet. It is not a production dedicated server.

## Build and verification

The ZIP is assembled from the project's Release build and runtime dependencies. It includes upstream license and author files, vcpkg dependency notices, version/source metadata and MT-FILES.sha256 (hashes of each staged file). Download the Actions artifact and extract it once; its root contains openmw-launcher.exe, not a second archive. The independently generated release ZIP and its archive SHA256 stay outside the artifact; they may be used for future public release publication. Compare the release ZIP SHA256 using Get-FileHash if downloading that release ZIP. Optional command-line utilities are in tools/, upstream documentation and release notes are in docs/. All commands below assume the extracted game root as the current directory. The workflow tests the extracted archive and keeps diagnostics separate. CI artifacts are development candidates, not a public release or a signed installer. The archive's exact source is the commit in MT-BUILD.json; source repository: https://github.com/roxas458/Morrowind-Together ; OpenMW upstream: https://gitlab.com/OpenMW/openmw ; TES3MP/CrabNet source: https://github.com/TES3MP/CrabNet/tree/19e66190e83f53bcdcbcd6513238ed2e54878a21 . Review third-party redistribution notices and corresponding source obligations before public binary publication.

When reporting a problem, include MT-BUILD.json, exact steps, server/client logs and the matching content list. Remove personal paths and other private information from logs before sharing. Do not upload commercial data or personal saves publicly.

## Release-candidate test checklist

Record the build commit, elapsed time and pass/fail for each item. Test with disposable character saves and a fresh server profile first.

- Two Windows PCs: both players enter the same private session; roster and status show both.
- Same interior and exterior cells: avatars appear, move, hide and return appropriately.
- Supported ordinary items, doors, containers and NPCs: verify updates on both screens; record unsupported or divergent interactions rather than assuming success.
- Guest disconnect/reconnect, host remains online; check for stale avatars or replicated objects.
- Stop and restart the server normally; verify the shared checkpoint and individual character saves separately.
- A longer real session with the intended game data, including Tribunal/Bloodmoon if used; report actual session duration and observed issues.

The CI suite is not a substitute for these human tests. Do not mark the release checklist complete from synthetic fixtures alone.
