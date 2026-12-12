# 1.0.0 RC3.3 — Remote player collision & guest dialogue

Source checkpoint, protocol 54 unchanged. No build or gameplay validation has been run.

Remote players have a separate movement-only native physics body following the displayed avatar's interpolated pose. No world reference, script or duplicate visible avatar is created; the collision group is excluded from default interaction and projectile queries. The body is removed on death, stale presence, scope loss, character load or disconnect. Normal actor collision rules apply. This is not authoritative server physics or a guarantee against transient overlap on delayed networks.

Dialogue openings submit one reliable request and wait for its exact revision. Earlier heartbeat echoes can be accepted using their own submission time. The server still grants only one conversation per static NPC, regardless of NPC cell owner. Opening timeout is four seconds; conversation lease is five seconds. Quest scripts and rewards remain local and are not generally synchronized.

Manual checks: walk into another player from each side, cross a narrow doorway, test stairs and exterior borders, disconnect while blocking a path, test guest dialogue with a free NPC, different NPCs at once, busy NPC retry, rapid close/open and delayed acknowledgements. Inspect MT_REMOTE_COLLISION_CREATED/REMOVED and MT_DIALOGUE_* logs. Do not release until Windows/Linux builds and two-peer native tests pass.
