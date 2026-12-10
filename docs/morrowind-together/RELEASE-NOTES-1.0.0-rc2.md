# Morrowind Together 1.0.0 RC2 — Stabilization (internal candidate)

RC1 is withdrawn from community testing due to gameplay issues reported during actual two-PC play. Do not distribute it as a playable release.

## Changes
- Added a dedicated 48px multiplayer toolbar icon and aligned the label with the other native OpenMW launcher actions.
- Preserve the native skeleton's vertical animation offset instead of resetting its Z accumulation axis, addressing the likely cause of remote avatars sinking below the floor.
- Reduce NPC publication interval from 500ms to 100ms (actual cadence limited by rendering and the outer snapshot loop), reduce server acceptance gate to 60ms and adapt correction intervals between 16ms and 33ms.
- Add a bounded door-intent request for guests: the server validates same-cell presence, identity, range, freshness and request rate before forwarding to the current cell owner; the owner applies only ordinary unlocked, untrapped, unscripted animated doors using native door mechanics.
- Add request codec and malformed-request rejection tests. No change to general object ownership or container permissions.

## Follow-up regression audit
- Advance the previous interpolated player pose before consuming a new packet. This prevents a stream of snapshots from repeatedly resetting interpolation at low frame rates.
- Refresh the remote NPC motion lease independently of a successful position correction; remove obsolete generated NPC replicas when the local player changes cells.
- Avoid full cross-cell NPC migration scans for actors already present in the destination cell.
- Determine guest door open/close intent from the latest authoritative snapshot instead of the local delayed angle; use measured elapsed time for remote door correction.
- Retry failed remote appearance/equipment updates with a bounded delay; contain exceptions in remote animation updates.
- Isolate launcher smoke-test settings from actual game profiles; preserve the toolbar style on palette changes.
- Added deterministic regression cases for continuous player snapshots at 10 FPS and door direction changes.

## Checks performed
The standalone C++20 interpolation self-test and door-motion assertions passed under GCC, using four header files whose Git blob hashes matched the branch. This is not a full client/server/launcher build or a multiplayer session.

## NPC movement and performance follow-up
- Interpolate each remote NPC on an identity- and authority-scoped timeline, using local observed update intervals (80–180ms blend duration). Advance the old target before processing a new sample, ignore obsolete sequences and never predict beyond the last authoritative state. Large jumps snap; cell changes/authority changes/session resets do not carry over the old track.
- Apply the interpolated native position directly, without a second exponential filter, and avoid scene/physics writes for negligible motion. Preserve the existing cell and identity checks.
- Adapt NPC correction scheduling to measured work: 16ms for passes under 2ms, otherwise 33ms. The actual cadence depends on rendering, frame cost and packet arrival.
- Reset residual local acceleration smoothing when an NPC is remotely controlled; rate-limit repeated server NPC authority-conflict logs while retaining the diagnostic.
- Add NPC correction counts and mean/max work times to periodic client runtime diagnostics.
- Verified the standalone C++20 timeline/player interpolation and correction-budget tests with GCC, including alternating 70/130ms simulated packet arrivals, stale sequence rejection, teleport and authority handoff; exact tested header blob hashes matched the branch. The Windows engine integration and real multiplayer performance remain unverified.

## Remaining validation
- These fixes are source changes, not yet proven by a new Windows build or real co-op test.
- Locked/trapped/scripted doors still require the owner; ordinary unlocked teleport doors retain existing behavior. Doors absent from the authoritative snapshot cannot be requested. No remote lock/key/trap changes or general scripting support.
- Verify remote player standing on flat floors, stairs and slopes, jumping, sneaking, swimming, and in interior/exterior cells, including different races and equipment.
- Compare guest NPC movement, animation, latency and frame performance at low and high ping. The rate increase can increase CPU/network cost.
- Test guest open/close and host synchronization, both directions, host/guest role changes, repeated activations, blocked doors, cell changes and reconnects. Test vanilla first.
- Do not publish until the fixes are confirmed in a real two-PC session.

Manual build only; no automatic publication. OpenMW 0.51.0, exact build matching, protocol 49 and existing world save format are retained.
