# RC2.9 private validation checklist

Use matching RC2.9 client/server builds, identical game data and disposable saves. Manual Windows workflow only; no automatic build or release.

- Test ordinary doors with both players, repeated requests, departure, delayed delivery and authority expiry.
- Test opening and closing containers, partial stack transfers and pickup/drop under the existing authority restrictions.
- Test handoff after pickup, omitted zero-count records, missing container payload, server restart, and conflicting saves. Confirm rejected acquisition is visible and never creates new items. Check reacquisition after a normal clean handoff and dense cells with truncated observations.
- Check teleport doors, traps, scripts and unsupported containers remain on their existing paths.
- Run cell progress, object authority, door codec, container delta and two-client world interaction tests when compilation is authorized.

No tests were run for this candidate.
