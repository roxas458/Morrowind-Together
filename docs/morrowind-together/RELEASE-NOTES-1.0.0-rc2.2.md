# Morrowind Together 1.0.0 RC2.2 — Multiplayer Combat & NPC Aggression

Private experimental candidate. Based on RC2.1; RC1 remains withdrawn. OpenMW 0.51.0, existing launcher, save format and exact-build protocol matching retained.

## Changes
- Native guest hit attempts can request a limited NPC cell-authority handoff; subsequent genuine hit attempts can retry after a bounded cooldown.
- Server validates authenticated participants, world replay, previous cell owner, current cell, NPC identity, fresh canonical snapshot, proximity, and absence of existing combat. Reject incomplete snapshots, generated references, missing statistics and dead targets. Rate-limit requests and prevent immediate ownership ping-pong.
- Transfer the last server-accepted NPC batch with a newly allocated sequence to the requesting client; broadcast the new ownership before granting the request. No arbitrary guest damage or transform is accepted in the request.
- Block new cell snapshots until the requesting client acknowledges application of the exact canonical seed. Unconfirmed transfers expire under the existing lease model; this is not a transactional rollback to the old owner.
- Preflight loaded native identities before requesting and applying a grant. Apply authoritative stats/poses, clear motion leases for transferred NPCs and resume the native AI against the requesting local player. Catch native handoff exceptions and log diagnostics.
- Added request/grant/ack codec regression cases and eligibility policy assertions to the client self-test.

## Scope and limitations
This is an interim cell-based solution, not full multiplayer combat targeting. Remote players are still visual avatars, not native AI targets on other clients. Simultaneous host/guest targeting, combat already in progress, generated or scripted target actors, cross-cell attacks, first-hit damage reconciliation, synchronized player damage and spell/projectile events remain unsupported or unverified. The initial local hit may be overwritten by the canonical seed; later owner-native attacks are expected to appear in NPC snapshots. The server guards a trusted private session, not a competitive anti-cheat model. Do not claim full retaliation or combat stability until tested.

## Validation
Standalone C++20 eligibility self-test passed with GCC: all seven copied header blob hashes matched the repository exactly. Packet codec tests are added but not executed. No Windows compilation, network integration test or real two-PC game test was performed for RC2.2. All players must use the exact same build. No automatic build or public release.

Test ordinary static actors in an idle cell, host and guest alternating roles, rejected claims during active combat, timeout/disconnect and same-cell state convergence. Verify original NPC animation and physics fixes, and inspect MT_GUEST_NPC_COMBAT_CLAIM_SENT, MT_NPC_COMBAT_HANDOFF_GRANTED, MT_NPC_COMBAT_HANDOFF_APPLIED and MT_NPC_COMBAT_HANDOFF_CONFIRMED diagnostics. Start with fresh test saves, not existing worlds.
