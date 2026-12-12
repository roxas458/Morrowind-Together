# 1.0.0 RC3.2 — NPC authority stabilization (development checkpoint)

Protocol 54 and save format unchanged. This source update is not a validated release.

- A native handoff now checks the full local actor roster at both offer and confirmation, refusing extra, missing, duplicate, generated or unsupported actors.
- Unsupported generated actors mark the capture incomplete rather than silently permitting handoff.
- Expired or out-of-scope publisher leases are not replayed to joining clients; stale confirmed transfer reservations are discarded.
- Client-side authority checks require fresh owner presence and matching cell scope; resumed stale presence cannot revive an earlier NPC cache.

Regression cases in npcCombatClaimSelfTest cover extra/duplicate actors, incomplete rosters, generated actors, different base/cell and differing local statistics. Run the existing transport and native two-peer probes manually before release. Ordinary guest targeting, concurrent combat, durable recovery and full quest synchronization are still open. No build or gameplay verification performed.
