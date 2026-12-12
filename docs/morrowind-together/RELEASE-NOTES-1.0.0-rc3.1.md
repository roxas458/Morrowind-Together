# Morrowind Together 1.0.0-rc3.1

Development build for private testing on a trusted network. Match the exact build and load order on both peers. Clients using protocol 53 cannot join. The server world format remains MTWORLD1 version 2. Keep copies of both the server world and local characters.

## Shared containers

Both the cell owner and the guest can use the existing container window for supported stores. A click requests a transfer into the inventory. Select a count, use Ctrl for one item or Shift for the stack. Drop a stack into the window to deposit. Take All sends one request. Wait for the contents to refresh before another action.

A transaction uses the original connection ID, a sequence, cell and inventory revisions, content index, reference, base record and operation. The server checks a live lease and current cell, computes both quantities, validates packet limits and flushes the configured world file before confirming. Repeated requests for the last operation get the cached outcome. Outdated owner captures cannot undo that transfer. An existing client reconnecting to the same server can query its outstanding receipt for ten minutes after the last operation while the server is still running.

Only deterministic unowned, unlocked, unscripted, non-respawning static ESM3 containers without traps or organic flags are candidates. Limits include 16 distinct simple records per container, 128 aggregate IDs per character and 64 captured objects per cell. Individual ownership, charges, souls, equipment state, enchantments, scripts, random loot and restocking require additional support. The server checks aggregate inventory quantities supplied by trusted clients. It has no independent ESM simulation. Same-character continuity, saving or loading during transfers, server or client process loss, native inventory changes racing confirmation and persistent receipts across restarts remain release blockers. Stop testing and retain logs on MT_CONTAINER_TRANSFER_REVIEW.

## Actors and world

Grounded motion uses a flag within the existing motion byte. Player models use native race scaling and the reference scale. Buffered motion can check walkable geometry within the engine step range. Check visually with real game data. Native guest AI targeting, concurrent combat authority, quest decisions, reward execution and dialogue script arbitration remain incomplete. The diagnostic remote actor fixture is separate from normal gameplay.

Before acquisition, the client can reconcile supported container payloads and decreasing static ground counts against the server archive using native reference matching. Missing, ambiguous and incompatible references remain protected. Generated references are excluded from this restore path.

## Validation scope

CTest covers packet decoding, object identity, inventory conflicts, world serialization and interpolation. The server test adds two CrabNet clients, conflicting simultaneous requests, replay of stale owner data, and a guest reconnect after the server commits Take All. The graphical fixture uses example content. None of these checks certifies a full Morrowind playthrough.
