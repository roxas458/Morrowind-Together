# Morrowind Together 1.0.0 RC2.3 — Native Multiplayer Actor & Combat Synchronization

Internal experimental candidate based on RC2.2. RC1 remains withdrawn. OpenMW 0.51.0, existing launcher and protocol 49 retained; all participants need the exact same build.

## Implemented
- Session-scoped bidirectional mapping between remote player GUIDs and local native reference handles. Reject duplicate handles, old generations and zero identities; remove mappings on departure or reset.
- Runtime-only remote-player marker copied with native references, with explicit exclusions in cell reference/moved-reference serialization and ordinary NPC capture. This is not a full save-safety certification.
- Validation-only native actor probe: create a native actor from an explicitly selected local fixture base, register it with the native world model, interpolate its network pose, resolve its reference through the real AiCombat target lookup without executing or stacking AI packages, and remove it on stale presence, cell changes, disconnect or generation reset.
- Restrict probes to same-interior-cell, eight actors, local mt_ci_ NPC fixture with empty scripts, inventory and spells. Require explicit MT_NATIVE_ACTOR_TEST_BASE and nonzero --mt-runtime-frames in a real fixture world (not synthetic render-validation mode). The fixture NPC and dedicated two-peer native test world are not supplied by this change.
- Keep render-only player avatars as the ordinary gameplay path. Hide probe models, exclude them from ordinary AI, local movement, damage/activation and combat-package insertion. Do not use this prototype as a live multiplayer character.
- Add accepted snapshot freshness bookkeeping (3 seconds) for the native probe; ordinary avatar behavior unchanged.
- Add the directory self-test to client runtime self-tests.

## Verification
The engine-independent directory self-test compiled and passed with GCC C++20 (-Wall -Wextra -Werror). The tested header Git blob hash a502376782065bd60ef7fd97e9c004ac7811c654 matches the branch exactly. This verifies only the mapping logic. The native target lookup probe, world lifecycle, collision, save exclusions, Windows compilation and network behavior have not been run. A dedicated fixture plugin and test world are still required.

## Remaining limitations
RC2.2's experimental cell handoff is still the ordinary gameplay combat path. The native probe is intentionally not a combat participant. Full simultaneous NPC targeting of remote players, authoritative attack/damage events and reconciliation, player health, combat animations and safe serialization of actual AI target references are not implemented. No automatic build or public release. Do not publish until the full engine and multiplayer tests pass.
