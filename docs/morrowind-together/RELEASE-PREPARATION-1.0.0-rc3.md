# Morrowind Together RC3 — Private validation

This is a test candidate, not a public release. Back up saves and use disposable profiles. Use identical legally installed Morrowind game data and mods and matching RC3 protocol 53 executables on both clients.

## Build gate

Manually dispatch the repository workflow .github/workflows/mt-windows-server.yml on branch validation-1.0.0-rc3. This workflow compiles the full Windows server, game, launcher and validation tools, runs existing integration and graphical fixture checks, verifies the packaged files and uploads the candidate artifact only if successful. No public release is created by this workflow. Inspect diagnostics on any failure. Do not equate synthetic fixtures with native Morrowind gameplay.

## Native two-player gate

Record commit, game data/mods, host/guest roles, approximate latency, reproduction steps and both clients' logs. Repeat with roles reversed and after reconnect:
1. Connect from different PCs; test launcher, session join, cell changes and disconnect.
2. Observe player position and feet on level ground, stairs, slopes, swimming, jumping and equipment changes.
3. Observe NPC walk/run/turn/idle motion, physical alignment, generated actors, crowded cells and migration. Compare host and guest.
4. Test guest attacks and NPC response, handoff before/after confirmation, delayed packets, simultaneous player combat, player death and rejoin. Native remote targeting is not finished; record failures rather than marking this passed.
5. Test doors, containers, pickups/drops, authority expiry, conflicting states and restart; check counts and no duplicate objects. Guest inventory operations remain limited.
6. Test supported journal transitions, conflicts, NPC dialogue open/close, rewards, script-dependent quests and incompatible saves. Full quest sharing remains unfinished.
7. Record FPS/frame-time, CPU, memory, network traffic and server load under comparable scenes and latency. Review both logs and world persistence.

Every check is pending until actually run and recorded. Resolve blockers in RC3.x before proposing 1.0.0 stable. No automatic publication.
