# Morrowind Together — development checkpoint

Branch: main. Development checkpoint: 1.0.0-rc3.5, protocol 56. Based on Codex head c0872b8bbb0339bbd597c3e60de0fedf19dff6b3 and subsequent receipt safety commit badbe5ca339b7f4dd952094a7aa37126bddf1846. All prior history retained.

## Post-Codex source review

Compared the RC3 base fac2e7e270a7d709a8545db04091f32e9c27616c with main (9 commits, 70 changed files at the start of this pass). Reviewed the principal newly added native bridges, network request/receipt paths, quest and dialogue gates, pose and migration changes, save format, regression probes and workflow entry points. This is a targeted static review, not a complete engine audit or certification of every changed line.

- Keep native container transfers, quest following, dialogue gating, grounded pose, Lua registration and recovery probes. Their presence does not establish in-game correctness.
- Unknown receipts stay pending and can be queried again. Failed native settlement stays quarantined for the same character, with no automatic retry or save; abandoning a character never credits the replacement.
- Keep shared-world restrictions during disconnect with a pending transfer.
- Stage archive and live container changes atomically at the value level. Add regression cases for missing bindings and invalid payloads.
- Reject stale inventory rows across server refreshes and container changes. Network probe waits for a definitive receipt, not Unknown.
- Expired/out-of-scope dialogue owners cannot keep a different player locked out of the same reference.
- Multiplayer workflows are manual only on main. Inherited openmw tag release workflow remains; do not create release tags.

## RC3.2 — NPC authority and native roster safeguards

- Reject handoff preflight when the receiver's full native roster is incomplete, differs from the canonical static identities, or contains generated/duplicate actors. Compare identities without requiring matching local death statistics. Recheck at both offer and confirmation.
- Unsupported generated actors now make native capture incomplete rather than falsely advertising a complete roster. Existing supported actor snapshots remain available.
- Server expires invalid NPC leases before join replay, checks publisher cell scope during expiry, and removes confirmed handoff reservations when their new owner's lease is gone.
- Client requires live owner presence and cell scope for remote NPC authority, and discards old NPC caches before accepting a resumed stale presence.
- Added regression cases to the existing combat-claim self-test. No protocol change, automatic build, release or gameplay test. The changes do not implement general native guest targeting or concurrent combat.

## RC3.3 — Remote player collision and guest conversations

- Ordinary remote avatar poses now drive detached native Bullet actor bodies using a movement-only collision group. Native actor sweep/overlap/step logic treats these as actors; default gameplay rays, projectiles, scripts, cell registration and saves do not include them. Bodies follow the same interpolated and ground-corrected visual pose. Dead, hidden, stale, disconnected and out-of-scope players lose their collision body. The validation-only native actor fixture is not duplicated.
- Guest dialogue openings no longer replace the reliable request while awaiting confirmation. Track exact submissions for delayed heartbeat echoes, cap request history, retain server serialization per NPC and explicitly acknowledge invalid scope. The opening deadline is four seconds and the dialogue lease five seconds. Added request-history regression cases.
- Static code review only; no build, CI dispatch or live two-player validation. No new native AI targeting or shared dialogue script execution. Network latency can still cause transient overlap and local collision shape depends on game content. Re-test ordinary NPC greetings for both host and guest, busy NPC, immediate actor switch, high latency, death, interior/exterior transitions and disconnect.

## RC3.4 — Shared world pickups and expanded containers

- Reused the inherited TES3MP Container/ObjectDelete/ObjectPlace separation as design reference; current bounded authoritative transaction protocol remains in use. Static ground pickups (including scaled unowned vases) now use a server-confirmed GroundTake transaction for owner and guest. One accepted world-count change and inventory credit, with persisted receipt, range check, replay and stale-snapshot protection. Ordinary activation and inventory pickup are intercepted before local credit. Committed counts are applied to the cell owner, guests and archived loaded cells even if the publisher omits a tombstone.
- Increase snapshot bounds from 64 to 128 references and 16 to 32 item IDs per container, with 16 KiB aggregate payload budget and 48 KiB wire cap. Add ordinary unenchanted apparatus, equipment and tools with default condition to supported deterministic records. Ownership, enchantments, explicit condition, souls, random/respawning/quest stores, and generated item pickups by guests remain unsupported. The old owner-only fallback is not a general shared inventory implementation.
- Protocol 55 required; world file version 4 reads old versions 1–3. Existing save format for local characters is unchanged. Back up world file and .bak before changing versions. No automatic builds or gameplay tests. Regression source checks added for competing pickups, stale owner snapshot, wrong identity, wire codec and receipt persistence.

## RC3.5 — Persistent item placement and extended container coverage

- GroundDrop and GroundTake share the receipt and reservation path. Placement creates a server-owned, cell-scoped ID in the persistent archive, independent of the current object publisher. Both peers materialize the same drop; server-owned drops do not appear in client owner snapshots. Server rejects client-injected drop IDs, validates cell/range, prevents reuse and credits only accepted takes. There is a separate bounded capacity of 16 simultaneous server-owned drops per cell in addition to 128 native references. Network replicas are omitted from character saves and cannot be picked up through the old local fallback.
- Standard inventory/HUD placement for host and guest is routed through the new operation for supported items. Cursor/ground ray provides placement position. Legacy generated objects remain separate and not universally transferable.
- Unowned, unlocked, non-respawning containers with safe positive leveled lists can now use a resolved owner seed; validation traverses nested lists with a cycle/depth/work limit. Resolve at most four new eligible lists per owned cell per capture pass. This changes loot generation timing to cell-authority acquisition. Base-record enchantments are allowed only with otherwise default item state and unchanged charge. No arbitrary item-instance serialization, custom soul/condition/enchantment charge, traps, ownership/crime, scripted or respawning inventory, or full TES3MP parity.
- Protocol 56 and world archive version 5; old versions 1–4 can be read by the new codec. Back up character and server saves before upgrade. Added pure regression cases and a two-peer transport probe. Tests not executed; no CI/build/release dispatched. Native gameplay, placement geometry, random loot behavior and performance remain unverified.

## Outstanding release blockers

1. Durable client-side transfer escrow across process termination and backup rollback; atomic native settlement and a recovery UX. Current quarantine is deliberately conservative, not recovery. Unsupported inventories, scripted/restocking containers, corpses and ground transactions still need real synchronization.
2. Native NPC targeting of ordinary guest avatars, concurrent combat ownership, player damage/death, magic and generated actors. Existing idle-cell handoff and validation-only remote actor fixture are not full co-op AI.
3. Grounded pose and scale require real visual testing on stairs, uneven terrain, bridges, jumps and varied races. No measured improvement asserted.
4. Quest following is opt-in and limited to a validated single journal step; rewards, quest scripts, branching decisions, globals and world effects are not fully synchronized. Dialogue lease serializes openings, not arbitrary scripts or trade.
5. Exact same content/load order is required. Validate Tamriel Rebuilt / Project Tamriel and saves separately; do not promise arbitrary mod or MWSE compatibility.
6. Verify all modified C++ code on Windows/Linux, protocol preflight, transfer/pose/quest unit tests, two-peer and restart probes, and real gameplay before release.

## Validation

No build, CI dispatch, release, or gameplay test was performed during this pass (requested manual-only workflow). Tests added but not executed. Keep backups before testing MTWORLD1 v3. Do not label this candidate stable until the release blockers are resolved and actual tests pass.
