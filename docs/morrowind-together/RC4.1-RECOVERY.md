# RC4.1 recovery evidence (development checkpoint)

This increment preserves the RC4 wire protocol (58) and native OpenMW save format. It is not a complete RC4.1 release.

If the client refuses to connect after a crash, stop the server and preserve its primary archive, backup, temporary files, and the complete client save directory and mt-uncheckpointed-transfers.log. Do not remove the marker to bypass quarantine. Use singleplayer with copies for inspection, not with the live shared character.

MT1 records contain origin, sequence and cell revision only. MT2 adds a hex-encoded diagnostic payload with server endpoint (not a durable world identity), base save path if known, cell, object, operation, position, pre-transfer inventory and planned delta. An entry can precede a failed send or reservation; it is not an authoritative receipt. Repeated keys and incomplete records require manual review.

After a successful native checkpoint, a numbered .mt-checkpoint.N file contains MT-CHECKPOINT1, the native save length and decimal FNV-1a 64-bit fingerprint, then the journal. Compare the fingerprint with the native file before using evidence; the name alone does not identify a generation. Do not delete these files while recovery is outstanding. This hash is non-cryptographic. The journal and archive do not provide power-loss durability or cross-process locking.

The next integration must reconcile exact requests against authoritative persisted server receipts and establish stable world and character identities before applying any item delta. Full native world import/export and coordinated host/guest saves remain open. No automatic build or release was requested for this increment.
