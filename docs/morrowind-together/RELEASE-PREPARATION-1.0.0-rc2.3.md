# RC2.3 private validation

Build the branch manually with existing Windows validation workflow. Keep original game installation and saves unchanged; use a disposable test profile and matching binaries on both PCs.

1. Verify all existing self-tests, including MT_REMOTE_ACTOR_DIRECTORY_OK.
2. For the native prototype, prepare a dedicated fixture plugin with a valid scriptless, inventory-free, spell-free ESM3 NPC base whose ID starts with mt_ci_, and a loaded interior test cell. The fixture is not yet included.
3. Run bounded native runtime validation with MT_NATIVE_ACTOR_TEST_BASE set to that fixture ID and --mt-runtime-frames set; do not use synthetic --mt-runtime-remote for this probe.
4. Verify MT_NATIVE_ACTOR_PROBE_BOUND, MT_NATIVE_ACTOR_TARGET_PROBE_OK, and MT_NATIVE_ACTOR_PROBE_REMOVED. Inspect identity, transforms, disconnect, stale snapshots, cell changes, and save exclusions; check ordinary NPC counts and original rendered avatars.
5. Probe actors must never engage AI or receive gameplay damage. Full remote combat remains to be developed; verify the RC2.2 handoff separately.

No public release. Use the original OpenMW content files and exact matching client/server builds. No automatic builds.
