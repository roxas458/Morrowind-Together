# RC2.4 private validation

1. Build Windows RC2.4 manually; verify protocol 50 in the server, launcher browser and archive manifest. Reject older builds.
2. Run all client self-tests, particularly MT_PLAYER_COMBAT_SNAPSHOT_CODEC_OK, MT_PLAYER_TRAFFIC_POLICY_OK and MT_DEFERRED_NPC_HIT_OK.
3. Test remote avatar animation capture and playback on two PCs: supported attack, block and spell visual segments, transition to idle, reconnect, and missing animation fallback. Verify no remote gameplay text-key execution.
4. In an eligible idle static-NPC interior, test one native guest hit and confirm the canonical seed, handoff acknowledgment and MT_DEFERRED_NPC_HIT_APPLIED. Compare health on both clients and confirm no duplicate hit. Use fresh disposable test saves.
5. Test rejected claims, already engaged NPCs, incomplete snapshots, cell transition during the request, stale grants, timeout and disconnect. Unsupported simultaneous combat, spells and complete player-damage sync remain separate work.
6. Validate RC2.3 native actor probe with a dedicated fixture plugin and world before enabling actual native multiplayer targets.

Do not publish this candidate until native integration and regression tests pass. No automatic build.
