# 0.9.9.3 — Integrated Server Management

- Extend the existing OpenMW Multiplayer dialog with separate host and guest endpoints, ASCII server name, player capacity (1–64), Start, Stop & Save, Restart and Join My Server.
- The launcher owns one persistent QProcess controller. Closing the multiplayer dialog or joining the game does not stop that process. The main launcher remains open; closing it while hosting requests graceful shutdown and requires closing again after the process has stopped.
- Native server readiness and player counts are reported over process output. Recent logs (300 lines, bounded line size) can be exported. A restart is attempted only after a normal exit and a successful final save marker.
- The local stdin control channel is opt-in. STOP or pipe EOF exits through the existing network loop and final world-storage flush. No remote administration port or forced termination in the normal UI.
- All new native persistent server starts acquire an OS-held lock on the world path; previous binaries do not honor this lock. The lock file can remain on disk; the OS releases its handle at process exit. Do not mix old binaries or edit the lock file during operation.
- Keep generated content manifests and server.cfg unchanged, applying name and capacity as process arguments. Same content and host endpoint reuse the same world. Changing the host address/port still chooses another profile; named profile management is planned separately.
- New optional packaged tests exercise Qt restart, native lock contention and EOF shutdown. Keep all existing tests, game protocol 49 and MTWORLD1 v2.

No configurable client password, full public hosting, real two-PC session or successful new Windows build is claimed. Workflow is manual-only; no automatic build is triggered on commits. Test the previous discovery fix and this update together.
