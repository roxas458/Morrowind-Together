# Morrowind Together 1.0.0-rc3.1

Development build for private testing on a trusted network. Match the exact build and load order on both peers. Clients using protocol 53 cannot join. The server reads MTWORLD1 versions 1, 2 and 3. The next successful write uses version 3. Old servers cannot read it. Before testing, copy the server world and its .bak file to a separate directory and back up local characters. To downgrade, restore the original pair with the old server. The OpenMW character format is unchanged.

## Shared containers

Both the cell owner and the guest can use the existing container window for supported stores. A click requests a transfer into the inventory. Select a count, use Ctrl for one item or Shift for the stack. Drop a stack into the window to deposit. Take All sends one request. Wait for the contents to refresh before another action.

A transaction uses the original connection ID, a sequence, cell and inventory revisions, content index, reference, base record and operation. The server checks a live lease and current cell, computes both quantities, validates packet limits and flushes the configured world file before confirming. Repeated requests for the last operation get the cached outcome. Outdated owner captures cannot undo that transfer. An existing client reconnecting to the same endpoint can query its outstanding receipt. The server stores up to 4096 last outcomes by original transport number. It saves accepted outcomes in the same generation as the updated container. Conflicts are included on the next save. Disconnected entries expire ten minutes after the last request or server restore. Restoring an older backup can discard newer transfers.

Only deterministic unowned, unlocked, unscripted, non-respawning static ESM3 containers without traps or organic flags are candidates. Limits include 16 distinct simple records per container, 128 aggregate IDs per character and 64 captured objects per cell. Individual ownership, charges, souls, equipment state, enchantments, scripts, random loot and restocking require additional support. The server checks aggregate inventory quantities supplied by trusted clients. It has no independent ESM simulation. The client reserves the exact unequipped deposit before sending. A failed send or explicit refusal returns the reservation. An accepted pickup credits the current inventory exactly once, preserving other changes to the same stack. The engine blocks saves and live character swaps during a pending transfer. If disconnected, reconnect before saving. Loading a different game abandons the old character and prevents credit to the new one. Client process loss, an unknown outcome, restored backups and arbitrary inventory scripts remain release blockers. The client cannot safely infer a refund on an unknown result. Stop testing and retain both saves and logs on MT_CONTAINER_TRANSFER_REVIEW.

## Opt-in quest journal

Back up your test save. Use /mt quests to find the journal ID, then /mt questfollow <id> on each character who wants to receive journal entries for that quest. Use /mt questfollow to list, /mt questunfollow <id> to stop one and /mt questunfollow to stop all. Consent resets on character load and connection changes. An entry already written to the native journal stays there.

The client waits for its own acknowledged journal, a fresh active server authority and an exact remote history. Only one unambiguous first entry or immediate next entry can be inserted per tick. Changed branches, gaps, incomplete histories, observed rewards on the proposed stage and terminal entries stop automatic progression. /mt questapply and /mt questfinish remain manual tools. Journal insertion triggers the normal local Lua notification. A journal entry can affect scripts and does not prove that conditions, required items or world changes match. Do not follow personal or branching quests.

## Conversations

Two players can talk to different actors. For the same static ESM3 reference the server grants the first opening and rejects a conflicting one. Retry after the first conversation closes. Ordinary activations and scripted greetings through the native dialogue window wait for confirmation. The client resolves the actor again and checks cell, identity, distance, life state and current GUI mode. Opening times out after two seconds. A granted conversation needs a heartbeat every second and expires after three seconds without renewal.

Other players can inspect topics and choices through the existing console commands. They do not execute the speaker's scripts. Generated actors and unsupported references retain native behavior. A delayed or refused ForceGreeting may affect scripts that expect an immediate response. The lease serializes openings only. It cannot roll back effects already run, serialize all trade windows or deduplicate quest rewards across separate conversations.

## Actors and world

An idle cell stays under its existing NPC publisher during a guest combat request. After the guest checks native bindings, the server rechecks player presence, range, the static roster and combat state. Only then can ownership move. The new owner gets the newest position and statistics, with a new sequence, before consuming the retained local hit. An existing fight, a generated actor or an incomplete snapshot prevents transfer. No client sends damage values.

Grounded motion uses a flag within the existing motion byte. Player models use native race scaling and the reference scale. Buffered motion can check walkable geometry within the engine step range. Check visually with real game data. Native guest AI targeting, concurrent combat authority, quest decisions and reward execution remain incomplete. The diagnostic remote actor fixture is separate from normal gameplay.

Before acquisition, the client can reconcile supported container payloads and decreasing static ground counts against the server archive using native reference matching. Missing, ambiguous and incompatible references remain protected. Generated references are excluded from this restore path.

## Validation scope

CTest covers packet decoding, object identity, inventory conflicts, world serialization and interpolation. The server test adds two CrabNet clients, conflicting simultaneous requests, replay of stale owner data, and a guest reconnect after the server commits Take All. A separate test terminates a disposable server after commit, restarts it from disk and checks recovery in the original guest without a second debit. The graphical fixture uses example content. None of these checks certifies a full Morrowind playthrough.
