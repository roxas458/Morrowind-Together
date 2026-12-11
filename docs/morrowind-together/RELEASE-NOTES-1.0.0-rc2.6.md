# Morrowind Together 1.0.0 RC2.6 — Native Multiplayer Combat & Player Authority

Internal stabilization candidate based on RC2.5 (commit 2f1b39a37fd6a217b5ee254a1a9c56f37d9dc630). OpenMW 0.51.0 and the original launcher are retained. Protocol 52 is required because the combat ACK now has a server-to-client confirmation meaning.

- The requester retains one local hit and performs native identity preflight before sending the ACK. Deferred hit replay requires a matching server confirmation.
- The server checks authenticated identity, matching claim, canonical sequence, current cell, lease and known living requester before sending confirmation.
- Provisional cell seeds block local NPC publication and are treated as replica state until native application completes. The engine repeats identity preflight after confirmation, applies canonical state and consumes the hit once; provisional state is released on success or lease expiry.
- Pending confirmation is cleared on disconnect, cell change or seed expiry. Unknown/dead requesters cannot acquire a combat handoff.
- Added malformed actor regression coverage. Version labels, packaging and browser expectations updated.

Limitations: this is not a transactional rollback system. Partial native mutation on an exception remains possible; expired seeds rely on ordinary lease recovery. The native remote-player probe remains validation-only; full NPC targeting of arbitrary guests, simultaneous hits and player damage/death authority are not implemented. No build, codec test, or native game test has been executed for RC2.6. No publication.
