# 0.9.9.7 — Clean Package & Multiplayer Validation (in progress)

This change is the packaging cleanup portion of the final validation stage.
- GitHub Actions now uploads the pristine staged game directory as its own single ZIP, not the prebuilt release ZIP inside another ZIP. Extract once and run openmw-launcher.exe.
- Keep a separately generated ZIP and its SHA256 in the runner output for future GitHub Release use; do not nest or publish them in the game artifact.
- Remove known empty development directory skeletons copied by CMake (tools/morrowind-together/client, try-compile/temp); fail on unexpected files rather than silently discard runtime DLLs.
- Group optional manual CLI scripts under tools/ and upstream documentation/release notes under docs/. Preserve the game, launcher, server, setup/import utilities, all runtime DLLs, resources, plugin directories, configuration, licenses and notices.
- Adjust all packaged test scripts and documentation for the new layout. No Python required for ordinary managed hosting and joining through the launcher; Python remains needed for optional private registry and manual utilities.
- Create per-file SHA256 manifest and recheck the untouched staging directory after runtime tests. Test saves, profiles, logs, debug/test binaries, graphics fixtures and extracted test copies are not uploaded as game files.
- Keep the launcher layout, engine 0.51.0, protocol 49 and save format MTWORLD1 v2 unchanged.

The code has not been compiled or run for this candidate; no automatic workflow or public release was started. Previously installed files, user worlds and backups are untouched. Full multiplayer validation is still required.
