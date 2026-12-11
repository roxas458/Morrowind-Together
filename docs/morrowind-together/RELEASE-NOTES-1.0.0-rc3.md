# Morrowind Together 1.0.0 RC3 — Final Multiplayer Validation

Validation candidate based on RC2.11 (e0215dfa35a01c4ffe318251dad57bf25d0faa36). Includes RC2.6 through RC2.11 in the same commit ancestry. OpenMW 0.51.0, original launcher and wire protocol 53 replaces protocol 52. Use matching RC3 build 2 client/server. Protocol 53 corrects the overflow of four message IDs; combat packets now carry a validated subtype within one byte-sized packet ID. Earlier protocol 52 clients are incompatible.

- Recognize a provisional combat handoff seed for the exact pending cell even when the global local send sequence advanced in another cell; do not lower that sequence. Validate the cached seed sequence when checking provisional ownership, block ordinary publication while a claim is pending, and expire the retained claim/hit.
- Recheck handoff batch count, sequence and duplicate identities. Add regression assertions for the seed sequence race and malformed claims.
- Finish the confirmed native ownership change before replaying the consumed local hit, after canonical state application and native motion cleanup.
- Treat newly spawned avatars as a fresh snapshot and presentation snap so their first animation and body angles initialize consistently.
- Align launcher, server discovery, package, browser test and manual Windows workflow with RC3.

Validation status: targeted source review performed; complete Windows compilation, automated integration tests, actual two-player Morrowind tests and performance measurements are NOT yet verified. No public release. The native remote-player fixture is not normal multiplayer AI; full guest targeting, simultaneous combat, player damage authority, arbitrary quest scripts, shared reward/inventory transactions, object reconciliation and vertical alignment remain unresolved or unverified. RC3 is not a stable-release certification.
