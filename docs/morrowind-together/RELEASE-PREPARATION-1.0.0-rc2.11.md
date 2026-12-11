# RC2.11 / RC3 private validation checklist

No build or automated tests were started for RC2.11. Use matching RC2.11 client/server builds, identical game data and disposable saves.

- Compare host and guest FPS, frame-time percentiles, CPU, memory, network bytes/second and server work against RC2.10 under identical workloads.
- Validate sparse and dense interiors, exterior cell transitions, mixed generated/static NPCs, unchanged and changing snapshots, packet delay/jitter and lost or delayed acknowledgments.
- Check that bounded captures remain incomplete when truncated, ambiguous identities are skipped, ownership heartbeats remain fresh, object archives retain previous safeguards, and conflict logs are bounded.
- Run the full codec, authority, interpolation and runtime regression suite after authorization to compile.
- RC3 must verify existing critical issues in a real two-client game, including feet alignment, NPC motion/aggression, ownership handoffs, quests, objects and reconnect. Do not mark the stable release complete on the strength of source changes alone.

No tests were run for this candidate.
