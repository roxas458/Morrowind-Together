# RC2.8 — private validation checklist

Use matching RC2.8 client/server versions, identical game data and disposable saves. Manual Windows workflow only; no automatic build or release.

- Compare host and guest walking, running, stopping, turning, sneaking and swimming on normal and jittery connections.
- Test jump-to-idle, jump-to-run, repeated jumps, swimming transitions, teleport snaps and room changes.
- Inspect avatar feet and vertical alignment on flat terrain, stairs and slopes with multiple races and equipment combinations.
- Verify equipment swapping and retry/reconstruction after an incremental update failure; verify original gameplay and ordinary single-player animation callbacks are unchanged.
- Compare combat segment timing and death/revival visuals. Verify that remote rendering never produces local gameplay effects.
- Run interpolation and remaining network/native regression tests when compilation is authorized.

No tests were run for this candidate.
