# RC4 private test preparation

1. Back up the entire native character directory, multiplayer user-data directory and matching server world archive with .bak/.tmp copies. Use isolated test profiles.
2. Load an existing OpenMW 0.51-compatible .omwsave with the identical content order. Import a copy into a new persistent server; verify initial supported active-cell observations. This is not a complete import of all saved cells/scripts.
3. Exercise manual, quick and automatic saves, overwrites, invalid files, character switches and reconnect. Verify that native remote replicas never become persistent local NPCs/items, and that previous backup files are not shown as playable slots.
4. Test supported take/put/drop requests, disconnect before receipt, crash before save and clean settled save. The local mt-uncheckpointed-transfers.log must persist after a crash and must never be discarded without checking server receipts and character data. A successful current-process save clears the marker only after settlement.
5. Test server restart with a valid primary, isolated first-write temporary, and corrupted primary with valid backup. Older/ambiguous recovery must refuse startup unless an administrator explicitly approves --allow-world-rollback after matching character/world backups.
6. Run mt-save-checkpoint-test, existing transport and world storage tests, then native two-peer gameplay. Do not mix old character backups with a newer world. RC4 is not certified stable until these checks pass. No automatic game builds or releases.
