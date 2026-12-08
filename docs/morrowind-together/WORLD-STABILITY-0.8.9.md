# 0.8.9 World Synchronization Stability

This final 0.8.x development stage preserves protocol 48 and world storage format 2, including the version 1 reader.

* Cell archives reject conflicting static reference identities in both complete and partial observations. Insignificant transform differences use existing object-state tolerances and do not generate new historical revisions. Merged snapshots are checked with the bounded object packet encoder before they enter the archive; an unencodable merge leaves the previous archive intact.
* Quest storage becomes dirty only when the committed path or retained reward evidence changes, not solely because a live owner or journal revision changes. Inconsistent retained reward evidence suppresses the live reward-observed flag. No items are granted from persisted evidence.
* Ordinary native time progression for a local owner retains the full frame interval. Follower corrections remain bounded. Replay fences must contain a nonzero quest-authority revision.
* The server invalidates cached journal/dialogue observations on stale or unavailable presence. A returning participant cannot use its stale presence to revive a previously expired lease; normal compatible reacquisition remains necessary. The existing per-session sequence watermarks remain in place.
* Storage decoding enforces record-specific packet size limits. After writing the temporary file, the server decodes and deterministically re-encodes it, requiring equality to the intended snapshot before promotion. An existing backup with a different world identity or unsupported version is not overwritten even if the primary is valid. The existing checksum is not cryptographic, and storage remains synchronous without platform-specific durable fsync.

New regression assertions extend the existing cell, time, replay, quest and storage tests to exercise the fixes above, including the unrelated-backup case. No build or test run is performed at this development stage.

## Next: 0.8.9 Windows Validation Build

Run the existing manual Windows validation workflow from the stabilization branch, with all earlier tests enabled. Verify the client and server compile, disk self-test passes, A/B/C probes and restarted D probe pass, expected replay ACK and authority rejection evidence is present, and the engine graphics runtime fixture passes. Inspect diagnostics, fix failures, and repeat before advancing to 0.9.x. Check native gameplay separately with compatible content and saves: exterior/interior movement, clocks across midnight, regional weather transitions, object handoffs, quest history and server restart. Current tests are synthetic and do not prove full native save restoration, persistent inventories/NPCs, or a release-ready cooperative game.
