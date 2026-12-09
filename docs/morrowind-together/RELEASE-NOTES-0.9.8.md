# 0.9.8 — Release Preparation

Channel: local-test candidate, Windows x64, protocol 49, MTWORLD1 v2.

## Validated baseline

Windows Actions run #51, commit fd76b23c5d5fb120b8d48bf031853eedc293b916:
https://github.com/roxas458/Morrowind-Together/actions/runs/48209052910

All stages passed: full server and OpenMW client compilation, runtime and restart recovery, graphics, and long-session test. The 105-second host reported 960 snapshot publications, 549 remote updates, and 192 world updates. Five guest rounds completed. The primary and backup long-session saves both passed the save checker. These are local automated results, not a human multiplayer playthrough.

## Cumulative changes since 0.8.9

Runtime budgeting and snapshot traffic suppression; player interpolation and NPC correction; client integration profiling and reduced redundant work; staged world recovery and session-generation cleanup; additional eligible ordinary books and clothing; clearer session status, help, player list and notifications; extended automated transport and save validation.

## New in 0.9.8

Portable candidate ZIP assembly, source-commit metadata, SHA256, dependency notices, local server profile generator, client starter, and installation/compatibility guide. CI must verify the newly extracted package, including graphical runtime, before a candidate artifact is uploaded.

## Release gates still open

New 0.9.8 CI result, real native-data testing, remote connectivity (the current client is loopback-only), representative multi-hour sessions, installation on a clean Windows PC, and third-party redistribution review. Do not tag or publish 1.0 until the intended release scope is supported and tested. No official TES3MP compatibility or full cooperative Morrowind/Tribunal/Bloodmoon completion is claimed.
