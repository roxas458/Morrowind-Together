# RC2.5 private validation checklist

Build this branch manually with the existing Windows workflow. Verify protocol 51 and use matching binaries and disposable test saves.

1. Run native client self-tests, including MT_NPC_TARGET_CODEC_OK, MT_NPC_COMBAT_CLAIM_OK and MT_DEFERRED_NPC_HIT_OK.
2. Confirm that NPC target metadata corresponds to the actual local-player AI package; observe npcTargets in MT_CLIENT_RUNTIME_STATS.
3. Exercise changing cells, stale presence, disconnect, death, duplicate/outdated target data, and avatar recreation on fresh presence.
4. Test eligible idle-cell authority transfer, rejection, and expiry without stale local combat packages. Check first-hit replay and both peers' NPC state.
5. Verify prior NPC interpolation and physics changes in a two-PC session before further architectural changes.
6. Complete the RC2.3 native proxy fixture and target resolution validation before enabling actual multiplayer AI targets or authoritative player damage.

Do not distribute this candidate publicly. No automatic build.
