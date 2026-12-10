# Morrowind Together 1.0.0 RC2.1 — NPC Animation & Physics Stability

Private stabilization candidate based on OpenMW 0.51.0. RC1 remains withdrawn. Includes RC2 fixes; no public release or automatic build.

## Changes
- Expose one shared remote NPC motion authority query through the native mechanics manager. Offline and locally controlled actors retain native behavior.
- Skip the local movement/gravity solver and queued physics position write-back for NPCs with a valid remote motion lease, while retaining their collision bodies. Reset residual movement velocity and inertia.
- Suppress animation-driven movement along all axes for remote NPCs. Avoid local initial ground snapping while the owner provides positions.
- Allow the remote motion lease to cover dead or temporarily animation-less actors; clear locomotion/combat state for dead actors.
- Avoid duplicate local fatigue restoration and drowning calculations on remotely owned NPCs. Other native effects remain unchanged.
- Clear remote NPC motion leases promptly when disconnecting or losing the snapshot set.
- Record MT_GUEST_NPC_COMBAT_AUTHORITY when a local player attacks a remotely controlled NPC. Guard against an empty attacker pointer.

## Known combat limitation (not fixed yet)
NPC AI executes on the cell owner. Other players are currently render-only remote avatars, not native actors that can be resolved as AI targets. A guest's local attack may start a local combat package, but the guest does not execute the NPC's AI and the owner does not receive an authoritative guest combat event. Local damage may be overwritten by the owner's next snapshot. Do not redirect attacks to the owner's player, enable duplicate AI, or claim this candidate fixes guest retaliation. Correct support requires an owner-routed attack event, target identity and an appropriate native target representation, damage reconciliation, and validation on two PCs.

## Validation status
Source changes reviewed; Windows compilation, native physics and real multiplayer have not been validated for RC2.1. In particular, test NPC collision and slopes/stairs, swimming/falling, corpses, reconnect and authority handoff, offline behavior, and guest attacks. Compare host and guest positions, animations, health and logs. See MT_GUEST_NPC_COMBAT_AUTHORITY and existing periodic NPC timing diagnostics. Use only private testing until guest combat is implemented and verified.

Protocol 49, world storage format and OpenMW launcher layout remain unchanged. Exact matching build required on all peers.
