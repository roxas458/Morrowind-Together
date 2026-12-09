# 0.9.9.1 — Multiplayer Launcher

Baseline: 0.9.9 build #56 passed every required CI step.
https://github.com/roxas458/Morrowind-Together/actions/runs/48292263272

- Restore upstream OpenMW launcher, installation wizard and INI importer builds; retain upstream UI, content profiles, graphics and settings.
- Add a Multiplayer toolbar action and Qt dialog for player name, numeric IPv4, port, Create / Start Server and Join Game.
- Native CRC32 manifest, server configuration and Lua requirement generation use the selected game profile; existing generated profiles must match exactly, with no overwrite of saves. The profile directory is scoped to content and endpoint. No Python required for these GUI actions.
- Launch packaged tes3mp.exe with separate arguments and resource/OSG paths, including offline play. Start the server detached in a separate Windows console. The launcher reports process launch, not network readiness, and does not supervise or stop it.
- Deploy Qt release libraries/plugins into the candidate ZIP and require an extracted launcher self-test for profile CRC, preservation of a sentinel save, endpoint validation and creation of the multiplayer dialog.
- Keep all previous native, LAN, generated server, archive and graphical validation gates. Protocol 49, storage v2 unchanged.

No real Radmin two-PC test, full wizard interaction, visual polish review, or actual host/join button execution is certified until manual testing. New GUI is English. No public release yet; Qt and other redistribution obligations must be reviewed.
