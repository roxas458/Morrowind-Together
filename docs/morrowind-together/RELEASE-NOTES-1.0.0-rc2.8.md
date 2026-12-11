# Morrowind Together 1.0.0 RC2.8 — Advanced Player Synchronization

Internal stabilization candidate based on RC2.7 (5f5c38eeea9715503c9701b9024ee21d021105ef). OpenMW 0.51.0, original launcher and network protocol 52 are retained. Use matching RC2.8 client/server builds.

- Advance the player's buffered position before selecting its visual locomotion. Retain the compatible walk/run/sneak/swim animation while horizontal interpolation approaches a stop; head/body angles and combat state still use the latest snapshot.
- Initialize the avatar's motion on the spawn frame. Reset stop alignment and apply current body angles immediately on interpolation snaps; no extrapolation or new collision behavior.
- Use native jump loop keys rather than a whole-clip loop fallback. On jump-to-idle transitions, play the native landing segment when available. Cancel the landing visual on a new jump, combat, death or teleport snap.
- When a newly received combat segment phase is more than 0.25 ahead of the local visual clock, restart the render-only segment at the received phase. Ordinary frames do not trigger this correction.
- If an incremental equipment update throws, request a full cosmetic avatar reconstruction after the existing two-second retry delay. Retain the previous node until a replacement is constructed.
- Block render-only animation text-key listeners centrally, while preserving internal animation loop keys.
- Add stop-alignment and teleport regression cases to the existing interpolation self-test. Update version labels, browser expectations and packaging.

Limitations: no build, self-test execution, or native gameplay validation has been performed. The landing transition is inferred from jump-to-idle animation changes; it is not an authoritative grounded-state packet and does not cover every jump-to-run landing. The model still uses the original native skeleton/vertical origin and no speculative ground offset is applied. Terrain penetration, foot planting, equipment failure recovery, combat phase correction and animation compatibility must be verified in the actual game. Remote avatars remain render-only; full guest targeting and simultaneous combat are still unresolved. No publication.
