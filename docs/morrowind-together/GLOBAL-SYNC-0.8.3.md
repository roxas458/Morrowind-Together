# 0.8.3 Global Variables Synchronization

Protocol 45 adds a typed global proposal and server-owned checkpoint. This is intentionally opt-in. The shared content schema currently allows only these existing ESM3 GLOB records:

| Record ID | Native type |
| --- | --- |
| mt_shared_short | Short |
| mt_shared_long | Long |
| mt_shared_float | Float |

Create one or more of these records with the corresponding types in a common content plugin loaded by every participant if you want to exercise the feature in native gameplay. No plugin is generated or distributed by this update; vanilla Morrowind has none of these records. Missing records are never created by network code. The first accepted nonempty snapshot fixes the schema for that server process. Clock variables, character-generation flags, crime/player state and all vanilla quest globals remain outside the allowlist. The registry validates exact integer bounds and finite representable float values (absolute value at most 1e9); malformed packets, duplicate keys and unknown or wrongly typed IDs are rejected.

Only the current world lease owner may publish changes. The proposal carries a monotonic sequence and the last confirmed global revision. The server rejects stale bases, conflicting owners and changes to the established schema. Unchanged confirmed values are not retransmitted. Losing the world lease freezes the global checkpoint, which is sent to newcomers. A successor must match the retained checkpoint before gaining permission to publish changes. There is no independent global lease; world authority controls it. No disk persistence yet.

The engine captures existing opt-in records and applies compatible checkpoints through native get/set global APIs, at most twice per second during loaded, unpaused multiplayer gameplay. All types and record presence are checked before applying. Nonowners' local changes to these dedicated variables can be overwritten by the shared checkpoint. The /mt globals console command shows the received revision, owner and values. This is periodic snapshot synchronization, not transactional execution of native scripts; intermediate changes may coalesce. It does not synchronize arbitrary Morrowind quests or their consequences.

Regression fixtures check Short/Long/Float codec roundtrips, integer limits, nonfinite floats, forbidden IDs, stale revisions, schema conflicts, ownership and compatible takeover. The two-client probe requires a changed global checkpoint to reach both clients. Tests are authored, not executed; native content must be validated in actual gameplay with a matching opt-in plugin. No Windows workflow is launched at this development stage.
