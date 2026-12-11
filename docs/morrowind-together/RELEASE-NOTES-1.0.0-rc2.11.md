# Morrowind Together 1.0.0 RC2.11 — Performance & Network Optimization

Internal stabilization candidate based on RC2.10 (e247223b6c105fc7eb76321a4ede6a735c02da1c). OpenMW 0.51.0, original launcher and wire protocol 52 retained. Use matching RC2.11 clients/server.

- Filter static NPC claims directly in the native binding resolver without copying full NPC batches each correction pass. Preserve ambiguous identity counts and generated actor handling.
- Stop expensive animation/statistics capture after filling the bounded NPC payload. Mark the observation incomplete, and reuse the native animation lookup for motion and combat capture.
- Separate unchanged acknowledged NPC updates (900 ms heartbeat) from unchanged unacknowledged updates (250 ms retry threshold). Do not suppress a changed payload. Preserve the existing publication/correction rates and protocol.
- Encode server NPC snapshots before committing their new state and move accepted NPC/object payloads into server caches rather than copying.
- Skip historical cell archive reconstruction for unchanged object heartbeats; continue echoing and renewing leases. Throttle repeated object authority conflict logs per peer to two seconds, clear throttle state on disconnect, and log accepted object changes rather than identical heartbeats.
- Add retry/suppression boundary regression assertions and update version labels, packaging, discovery and manual workflow.

Limitations: no build, automated test, profiling or gameplay validation has been performed. FPS, CPU, bandwidth and latency improvements are not measured. This does not resolve reliable-channel congestion for all changing snapshots, arbitrary high latency, or earlier gameplay limitations. No public release.
