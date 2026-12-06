# 0.5.0 NPC Synchronization — transport foundation

Protocol 21 adds bounded cell-scoped NPC batches. Static ESM3 references use content-file index and reference index, with base record ID, position, rotation and movement group. The first valid publisher for a cell owns its stream until leaving that cell or disconnecting. The server validates identity, cell, sequence, rate and packet size and relays accepted batches to participants. Client caches clear on session reset, publisher cell changes and departure. The current native client captures up to 32 static NPC/creature references in its current cell every 500 ms. /mt npcs lists cached batches.

The A/B runtime probe requires a real server echo and second-client receipt of an NPC fixture. Existing player and reconnect tests remain enabled.

This is capture and transport only, not full NPC gameplay synchronization. No remote NPC transforms are applied yet; AI remains local. Dynamic references, adjacent-cell streaming, authority timeouts, animation playback, combat, NPC spawning and persistence are later tasks. Loopback only. Windows validation pending.
