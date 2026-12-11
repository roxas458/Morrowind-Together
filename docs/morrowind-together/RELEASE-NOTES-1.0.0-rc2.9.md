# Morrowind Together 1.0.0 RC2.9 — World Interaction Synchronization

Internal stabilization candidate based on RC2.8 (3bbca0312703f54150d752ecf0c6cb29871735ec). OpenMW 0.51.0, original launcher and wire protocol 52 retained. Use matching RC2.9 client/server versions.

- Keep door request sequence watermarks per sender on the receiving client. Discard duplicate requests, requests queued over 750 ms, and requests whose sender has left, is stale, or changed cells. Recheck the local authority lease when draining the queue.
- Validate native door type, identity and cell before applying ordinary door intent; reject non-finite server distance checks. No remote trap, script, key or teleport execution.
- Preserve explicit static pickup tombstones and known container inventories in the bounded cell archive when later observations omit them. Missing container payload is not an empty inventory. Mark merged or payload-truncated observations incomplete.
- When acquiring an object lease, compare known static ground counts and known container contents with the archive. Reject a count increase, identity mismatch, missing positive stack or different/unknown known container contents. This is a conservative conflict fence, not a transfer transaction or automatic recovery.
- Extend existing cell progress regression cases for omitted tombstones, stale restored stacks and missing container payload. Update launcher, discovery, packaging and manual workflow labels.

Limitations: no build, automated test or gameplay test executed for RC2.9. The archive is bounded and may not retain all world objects; current owner changes and unsent actions are not transactional. A divergent, unloaded or truncated cell may fail acquisition until its state is reconciled. The guard does not cover every duplication path, generated item migration, scripted containers, trading or full guest inventory transactions. Remote guests remain restricted to existing supported door requests and local authority gates. Full simultaneous NPC combat remains unresolved. No public release.
