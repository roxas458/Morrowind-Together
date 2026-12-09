# Morrowind Together 1.0.0 RC1 — Withdrawn

**Withdrawn from community testing. Do not distribute RC1.** Two-PC testing found guest NPC stutter, sunken remote avatars, restricted door interaction and a misaligned launcher action. A stabilization candidate is being developed on `stabilization-1.0.0-rc2`. Existing RC1 build artifacts are retained only for diagnostic comparison.

**Experimental Windows x64 pre-release, not a stable release.** Built on OpenMW 0.51.0 with adapted TES3MP 0.8.1 networking and protocol 49.

## Changelog
- Modernized engine integration and native multiplayer transport.
- Integrated OpenMW launcher: private server browser, direct connection, hosting and server controls.
- Multiplayer content profiles, load-order and CRC32 compatibility checks.
- Independent server worlds, validated backups and restore.
- Russian/English multiplayer interface and cleaner single-extraction distribution.

## Testing
Use your own Morrowind installation; both players must use the exact same RC1 build, enabled plugins and order. Extract to a new folder. Run openmw-launcher.exe, configure Data Files, open Multiplayer, then host or join on a trusted private LAN/VPN. Use a fresh world and back up existing saves. Python is only needed for optional manual utilities or a private registry.

Please test connecting, joining and reconnecting, movement and animations, combat, NPCs, cell changes, inventory, dialogue, quests, time/weather, and saving/reloading/restarting. Start with the vanilla game and official expansions before trying mods.

Report bugs with build commit from MT-BUILD.json, host/guest role, enabled mods, reproducible steps, expected/actual result and relevant log excerpts. Remove personal data before attaching logs. Report via GitHub Issues if enabled, or share privately with the maintainer.

Known limitations: full two-PC gameplay and mod/Lua compatibility are not certified; no public matchmaking or authentication, no public hosting. Backup covers shared world state only. The existing native checks do not prove complete campaign synchronization. This candidate must pass the Windows build and automated runtime checks before binary publication. No commercial game assets are included.

Source: https://github.com/roxas458/Morrowind-Together (exact commit in MT-BUILD.json). OpenMW, TES3MP and third-party authors/licenses are preserved; review corresponding source and redistribution obligations before publishing binaries.
