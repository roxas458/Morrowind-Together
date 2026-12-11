# Morrowind Together 1.0.0 RC2.5 — Multiplayer AI & Targeting Overhaul

Internal partial implementation based on RC2.4. RC1 remains withdrawn. OpenMW 0.51.0 and the original launcher are retained. NPC snapshot format changes require protocol 51 and exact matching binaries.

## Changes
- Capture the native active combat package's actual local-player target GUID and include it in the NPC snapshot. Zero means no supported observed player target; NPC-vs-NPC and experimental proxy targets are not mapped.
- Target metadata is accepted only for an engaged living NPC with statistics, and normalized by the server against the authenticated publisher, cell scope and known player death state. Never execute AI commands from this metadata. Client runtime diagnostics report the count of fresh, in-scope observed player targets.
- Exclude stale remote player snapshots from avatar presentation using the existing three-second freshness check. Preserve the normal interpolation path and allow fresh snapshots to recreate the avatar.
- Clear obsolete local combat packages on an eligible idle-cell handoff before resuming native AI. Release unconfirmed handoff bookkeeping when the canonical seed expires or its publisher loses authority; this does not add transactional rollback.
- Add target policy and NPC packet codec regression tests; changes to observed target metadata are included in the existing NPC traffic comparison.

## Verification
Standalone target-policy C++20 test compiled with GCC (-Wall -Wextra -Werror) and passed. Tested header Git blob SHA 5ade8ca300e6168aa9ebd2e68af8da4cea378477 matches the repository exactly. The test covers owner identity, zero ID, stale presence, cell scope and death flags. The full codec, native runtime, Windows build and multiplayer tests have not been executed.

## Remaining blockers
This is observation and authority cleanup, not a full AI targeting overhaul. RC2.3 native player proxies are still validation-only and the ordinary combat path is RC2.2/RC2.4 cell handoff. Simultaneous NPC targeting of different players, actual target switching, player damage/death reconciliation and full magic combat remain unsupported. A dedicated native test fixture and successful Windows build are still required. No automatic compilation or public release.

## Follow-up: player status presentation and fixture target selection
- Refresh acknowledged player statistics at most once per five seconds when unchanged, and accept only an exact latest statistics echo. The local observed-target count now consults the local sent death state.
- Render remote death with a one-shot native death animation (when available), suppress locomotion/combat animation while dead, and restore normal motion after revival. This is presentation only, not damage authority or resurrection mechanics.
- Add deterministic nearest-target selection with a 20% distance hysteresis to the validation-only native fixture probe. It ignores dead, unknown, stale and unbound remote players; selection is diagnostic only and never changes gameplay AI. The origin is the local fixture player, not an NPC.
- No new packet layout; protocol 51 unchanged. A compile-time selector regression is included. Full engine, death animation, packet and multiplayer tests are still required.
