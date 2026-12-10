# Morrowind Together 1.0.0 RC2.4 — Advanced Combat & Damage Synchronization

Internal candidate based on RC2.3. RC1 remains withdrawn. OpenMW 0.51.0 and original launcher are retained. Player snapshots changed; protocol 50 requires matching RC2.4 binaries on all peers.

## Changes
- Capture the local player's supported native combat animation segment alongside ordinary movement. Encode and validate it in player snapshots; changes to the segment are no longer suppressed as unchanged motion.
- Render the received combat segment as an upper-body animation on the existing render-only remote avatar. Animation playback is visual only and must never execute gameplay hit or spell events.
- Introduce a locally retained first-hit record for the existing RC2.2 NPC cell-authority claim. While an NPC is remotely controlled, do not apply independent local onHit damage. For a local player's native melee/ranged hit attempt, request eligible authority and retain one bounded native hit result.
- The damage result is not transmitted in a network request. A matching, fresh grant carries the locally retained record; after applying the canonical NPC seed and sending the handoff acknowledgement, clear the native remote-motion lease and invoke the native hit handler once with the retained damage. Clear pending hits on cell changes or disconnect; rejected or expired claims do not authorize replay.
- Add codec, traffic suppression and deferred hit validation regression cases. Update version labels, server browser validation and packaging metadata to RC2.4/protocol 50.

## Verification
The standalone deferred-hit C++20 test passed with GCC (-Wall -Wextra -Werror), including negative, NaN, infinity and excessive-value rejection. The tested DeferredNpcHit.hpp Git blob hash 6157d324bd47c224c2f489411b056626eb8384f8 matches the repository. This verifies the data validation and conversion logic only. The packet codec, traffic test, native replay, animation behavior, Windows build and two-PC integration have not been run.

## Remaining limitations
This extends the experimental cell handoff and does not implement native multi-player AI targets in ordinary gameplay. Only one eligible first melee/ranged hit is retained per pending claim. Hits in ineligible cells, subsequent hits before the grant, and unsupported magical attacks on remote NPCs are not reconciled; independent replica onHit damage is suppressed. Weapon ID, enchantment/poison, projectile effects and complete upstream hit side effects are not retained by this prototype. The acknowledgment is sent before replay but the client does not wait for a separate server confirmation of that acknowledgment. No competitive anti-cheat guarantee. Full player health/damage synchronization, AI target switching, simultaneous combat, death/revive synchronization and native proxy lifecycle testing remain outstanding.

No automatic build or publication. Use disposable test saves and matching client/server versions.
