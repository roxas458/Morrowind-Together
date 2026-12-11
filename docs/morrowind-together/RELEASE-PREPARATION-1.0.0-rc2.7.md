# RC2.7 — private validation checklist

Use matching RC2.7 Windows client/server builds, identical game data and disposable saves. Manual workflow only; no automatic build or release.

- Verify NPC walking/running/stopping and direction changes at normal and irregular frame/network rates, comparing host and guest.
- Verify swimming, jumping, stairs, slopes, moving platforms, idle/death and script-controlled animation without duplicate movement or damage.
- Verify authority handoff, disconnect, lease expiration and cell migration. Check that native local physics resumes after release and that ordinary single-player behavior is unchanged.
- Run the existing NPC pose timeline and network regression tests when compilation is authorized.
- Verify remaining combat limitations before public release.

No tests were run for this candidate.
