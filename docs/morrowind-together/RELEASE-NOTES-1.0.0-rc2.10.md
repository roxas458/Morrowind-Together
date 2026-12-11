# Morrowind Together 1.0.0 RC2.10 — Quest & Dialogue Stability

Internal stabilization candidate based on RC2.9 (7f303270fc067c8ffb67f7b129f60f0a551af9b8). OpenMW 0.51.0, original launcher and wire protocol 52 retained. Use matching RC2.10 clients/server.

- Before initializing a committed quest path, compare every valid report against the longest observed path. A common short prefix must not hide incompatible branches. Expose bounded unresolved initial conflicts without persisting an arbitrary path. Once all paths agree by prefix, select the longest observed compatible path, with deterministic owner tie-breaking.
- Detect contradictory reward observations for committed stages from other reporters; mark persisted evidence inconsistent and suppress reward-observed status. Ambiguous local inventory and journal changes also mark reward history incomplete. Observations remain diagnostic, never item grants.
- Validate both journal snapshots before planning a native stage transition. Require a fresh remote player in addition to fresh journal and exact server authorization.
- Gate dialogue publication on replay readiness; reject active dialogue outside the sender's current cell scope, require a fresh remote player for dialogue status, and stop capturing a conversation with a dead NPC. No remote dialogue choices or result scripts execute.
- Add regression cases for three reporters with divergent initial branches, subsequent agreement, and conflicting reward evidence. Update launcher, discovery, packaging and manual workflow version labels.

Limitations: no build, automated test or gameplay test executed. Native stage application remains conservative, requires compatible history and supported unambiguous INFO records, and does not automatically start arbitrary quests or execute quest result scripts. Full shared dialogue, inventory reward transactions, arbitrary quest-global synchronization and script compatibility remain incomplete. The existing opt-in global schema is unchanged. Earlier RC2.9 authority conflict limitations and combat limitations remain. No public release.
