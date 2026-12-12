# RC4.2 development — persistent recovery evidence

Back up the complete server world directory and client save directories before migration. Server archive format 8 reads versions 1–7 and stores multiple receipt keys per transport origin; older executables cannot read version 8. The wire protocol remains 58, and native .omwsave records are unchanged.

Persistent servers no longer expire historical receipts by time. Capacity is 16384 records and the existing 24 MiB archive limit. No unsafe eviction or automatic compaction is provided. If the archive cannot commit a receipt, the server reports an unknown outcome instead of promising a definitive rejection. Never delete the journal or downgrade an active world to bypass this safeguard.

Offline audit (with the server stopped, using copies):

`openmw-mp --mt-audit-recovery world.mtw WORLD_ID mt-uncheckpointed-transfers.log`

The command also accepts the numbered RC4.1 checkpoint evidence file. It compares origin, sequence, cell revision and canonical request fields (cell, object, operation, count, item, inventory revision, drop position). MT1 evidence is insufficient to confirm an exact request. Missing receipts are unknown, not rejected. A matched request is not proof of player ownership, native inventory settlement or world identity. The optional checkpoint header is skipped; its native fingerprint and before/delta lines are not validated by this command. Exit code 0 means request matches only, 2 requires review, 1 indicates an input error.

Full host .omwsave import, NPC persistence, cross-player checkpoints, stable character IDs and offline export require further engine integration. This is a development increment, not a validated release.
