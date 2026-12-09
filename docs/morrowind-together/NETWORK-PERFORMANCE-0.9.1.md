# Morrowind Together 0.9.1 — Network Performance Optimization

## Implementation
- Suppress exactly identical player snapshots after the current session's world replay has been acknowledged locally. Keep a 500 ms full-state heartbeat. First publication and any position, rotation, cell, appearance, equipment, visibility or motion change are not suppressed.
- Existing engine cadence remains 100 ms. For a fully unchanged snapshot at this cadence, the steady-state theoretical rate is 2 rather than 10 publications per second; actual timing and savings depend on state changes and scheduling.
- Validate candidate snapshots even when unchanged. Do not increment the sequence or update the last-send timestamp on suppression or send failure. Reset cached state and diagnostics on disconnect.
- Serialize each accepted player snapshot once for all other connected preview participants instead of once per recipient. Preserve reliable ordered transport, replay and global visibility semantics.
- /mt netstats displays player, NPC and object snapshot suppression counts.

## Regression tests
The deterministic policy test covers initial publication, replay not ready, exact duplicates, heartbeat boundary, clock regression and state changes. The session probe checks actual suppression after replay and counter reset after disconnect/reconnect. Both markers are mandatory in the Windows runtime script, alongside all existing checks.

## Compatibility and limitations
Protocol 48, MTWORLD1 v2, packet layouts and authentication remain unchanged. No lossy quantization, packet dropping, new interest filtering or changed reliability modes. No measured bandwidth, FPS or latency results yet. Windows validation is deferred until the planned validation build; 0.9.0 is also not yet validated on Windows.
