# 0.3.1 Server Integration

Experimental source integration checkpoint; not a playable release.

- Engine: official OpenMW 0.51.0.
- Parent: 4561755f718552f89e0da7c5e655e67eadee89f9.
- Actual dependency: TES3MP/CrabNet (not stock RakNet), known upstream revision 19e66190e83f53bcdcbcd6513238ed2e54878a21.
- New opt-in BUILD_MORROWIND_TOGETHER_SERVER (default OFF) connects the original shared packet source manifest (110 translation units) and server target.
- Server migrated to C++20, explicit Boost dependencies, and current LuaJit include variable. The original CoreScripts API is not yet validated.
- Forwarding headers are generated in the build directory only for ESM headers relocated from esm to esm3. They do not solve the changed RefId, active spell, cell, creature or dynamic-record data models.
- Server startup uses OpenMW's SettingsFileParser and version API, standard filesystem paths, bounded port/player configuration and optional master client cleanup.
- Default server binds only to localhost and does not advertise to a master server. A test server should not be exposed publicly.
- Windows transport CI validates the small existing packet test, not the full server.

To attempt server compilation with the full OpenMW dependencies and a compatible CrabNet installation:
```
cmake -S . -B build/mt-server -DBUILD_MORROWIND_TOGETHER_SERVER=ON -DRakNet_ROOT=C:/deps/crabnet
cmake --build build/mt-server --config Release --target tes3mp-server
```

Known remaining blockers: protocol serializers still reference 0.47-era ESM data fields and string record IDs; the server's script functions must be reviewed against the current types. These are compilation and wire-compatibility issues, not solved by forwarding headers. Client networking is still disconnected from the modern engine. No server executable has been built or run by this checkpoint. The full server compile is an intentional diagnostic target.
