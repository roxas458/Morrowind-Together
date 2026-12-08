# 0.8.5 Persistent World Storage

World storage is opt-in. Start the server with its usual configuration and add:

```text
tes3mp-server.exe --world-save saves/world.mtw --world-save-id my-morrowind-profile-v1
```

The save ID is a nonempty printable ASCII token (up to 128 characters, no spaces), chosen by the operator to identify the world and its exact content profile. Keep the same ID and matching game files/load order when restarting. Use a new path and identity for an incompatible content profile. The label is not an automatic content manifest hash; existing network data-file checks remain independent. One server process must exclusively own the path. Storage is disabled without these options, so existing servers and isolated engine tests do not acquire a persistent world accidentally.

## Contents and lifecycle

A versioned binary MTWORLD1 container holds the confirmed world clock and time scale, observed global weather, retained regional weather targets, explicitly allowed typed globals and static cell archives/visit counts. The existing bounded packet codecs are reused with length-framed records. File size is capped at 12 MiB, region/cell limits remain 128/256 and each cell archive retains up to 64 supported object records. A checksum detects accidental corruption; it is not cryptographic authentication. Decoder checks record sizes, duplicate keys, type/range validity, identity, version, trailing bytes and nested cell validity before replacing in-memory state. The independent storage format is version 1; the wire protocol is unchanged (46).

Startup restores a verified primary or falls back to a valid matching backup if the primary is absent or corrupted. A wrong primary identity or unsupported format version fails closed; corrupt or incompatible generations without a valid matching recovery are never silently reset. All persisted owners are zero, so live GUIDs, leases, sequence counters and authority grants are never resurrected across processes. Existing late-join replay sends the restored checkpoint to clients. Full native save reconciliation is still a later stage.

Changes mark the storage dirty. At 30-second intervals and normal network-loop shutdown the server writes a new temporary file, closes and rereads it, copies the previous validated primary into a separately verified backup temporary file, then renames backup and primary within the same filesystem. A corrupted primary recovered from backup never replaces the good backup with corrupted data. On failure it logs the error, retains the dirty flag and retries at the next interval; a failed final flush sets a nonzero exit code. Temporary files are not treated as confirmed generations. The previous confirmed generation is retained as .bak. A recovered primary is repaired on the next flush. Keep independent backups. This is not a database transaction or guaranteed power-loss durability: standard stream flush/close and filesystem rename are used, not platform-specific fsync; abrupt termination can lose changes since the last successful flush. Disk work is synchronous in the server loop and may cause a brief hitch.

The file is not a native OpenMW saved game. It does not contain player inventory, NPC simulation state, arbitrary globals, quest journals, generated item instances or live activation events. Historical cell records remain read-only and do not automatically restore native objects. Content ID correctness is the operator's responsibility.

## Validation

```text
tes3mp-server.exe --check-world-save saves/world.mtw my-morrowind-profile-v1
tes3mp-server.exe --world-storage-self-test new-test-directory
```

The self-test requires a new directory and exercises all persisted record kinds, frozen owners, backup generation rotation, wrong identity refusal, corruption fallback/repair and unknown format rejection. The Windows runtime script invokes the disk self-test in an isolated path and enables storage for the existing A/B/C network fixture; after normal server shutdown it verifies the saved world, typed globals, regional weather and cell count. Real server restart/reconnect and native restoration validation are the next stage (0.8.6). No Windows build or tests have been run in this development step.
