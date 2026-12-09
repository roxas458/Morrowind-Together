# Morrowind Together 0.9.6 — Multiplayer UI & UX

## Interface
- /mt and /mt status now show the local connection phase, number of admitted players, session generation and persistent-world recovery status. Phases distinguish offline, waiting for own presence, waiting for world replay and locally verified world ready (the existing replay ACK has been queued, not a new server confirmation).
- /mt help groups every existing command by purpose; unknown commands point to help. /mt players sorts by server slot, marks the local player and muted peers, and shows the latest available remote cell or pending snapshot.
- Native message boxes announce readiness and disconnection on transitions, not every frame. Join/leave notifications are coalesced per frame only in an already-ready session, preventing initial roster replay notifications. Remote chat remains in the escaped console. Notifications use fixed local text and counts, not arbitrary remote strings.
- Startup/reconnect errors now explain the existing transport error codes; reconnect retains the existing successful destination. No address entry, asynchronous connect, automatic reconnect or graphical server browser is introduced.

## Validation
Compile-time UI phase assertions and the three-cycle reconnect probe check offline, admission and ready transitions, and reconnect availability. Windows runtime requires MT_MULTIPLAYER_UI_POLICY_OK and MT_MULTIPLAYER_UI_SESSION_OK. Graphical validation requires the readiness state log; visual inspection of notifications is still pending. Existing validation markers retained.

## Compatibility and limitations
This is an incremental native notification and console UX update, not a new main-menu panel or HUD overlay. Text is English, as in the existing multiplayer console. Connection bootstrap still targets loopback and initial connection failures still abort startup. Network protocol 49, packet layouts and MTWORLD1 v2 are unchanged. Full Windows compilation and tests have not run for this revision.
