# Morrowind Together 0.9.7 — Long Session Validation

- Preserve all existing native server, client, graphical and restart validation.
- Fix runtime Lua protocol assertion to 49 (0.9.5 changed the protocol but the old fixture still expected 48).
- Add a dedicated loopback test on port 35677 with a fresh world and two independent client-check processes: one continuous 105-second host and five 12-second guest sessions with four reconnects. Both publish movement, confirm inventory acknowledgement and check world revision progression. The host checks five guest admissions/departures and empty remote caches after the guest leaves. Both assert bounded roster/snapshot/inventory sizes and clean disconnect.
- Run a separate server for up to 135 seconds with the normal 30-second autosave interval. Require six accepted handshakes, presence joins/leaves and replay acknowledgements, at least three successful saves, clean shutdown and readable primary/backup files.
- Collect process private bytes and working set every five seconds in memory.csv. These are diagnostic samples, not proof of no memory leaks; no arbitrary performance pass threshold. Keep logs and saves as CI diagnostic artifacts.
- Windows build validates the cumulative 0.9.0–0.9.7 work. No test requirements removed. No commercial content, real human gameplay, WAN connectivity or multi-hour graphical soak is tested by the new transport scenario. Protocol 49 and MTWORLD1 v2 unchanged.

Status: pending CI execution. Do not mark the release validated until compilation and all tests pass.
