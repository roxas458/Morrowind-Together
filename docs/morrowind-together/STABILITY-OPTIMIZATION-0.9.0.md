# Morrowind Together 0.9.0 — Stability & Optimization Foundation

## Changes
- Server packet drain yields after 256 packets or a soft four-millisecond budget, whichever comes first after at least one packet is handled. No packet is dequeued when the budget is exhausted. Receive order and reliable transport semantics are unchanged.
- Background NPC/object authority expiration is scheduled every 50 ms instead of scanning the maps every loop. Immediate expiration and authority checks in packet handlers and reconciliation remain in place.
- Script timers and scheduled maintenance get a chance to run between drain batches, even when input is continuously queued.
- Server emits MT_RUNTIME_STATS every 30 seconds and at normal shutdown: ticks, packets, budgetStops, maxWorkUs (loop work excluding sleep) and maxSaveUs (maximum elapsed flush attempt). A budget stop is not proof of a backlog. These are aggregate diagnostics, not latency or FPS measurements.
- Server --version reports Morrowind Together 0.9.0. TES3MP upstream version, wire protocol 48 and MTWORLD1 storage version 2 are unchanged.

## Tests
Run tes3mp-server.exe --runtime-budget-self-test. The deterministic checks cover count exhaustion, soft deadline, guaranteed first packet, next batch reset and aggregate counters. Existing PowerShell runtime validation now requires this self-test and a nonempty metrics report in addition to its previous assertions.

## Limitations
A single expensive handler or synchronous world save can still exceed the soft budget. Actual throughput and frame time improvements have not been measured. The client already has a per-poll count bound; client interpolation, traffic optimization, save scheduling and sustained multiplayer benchmarks remain later stages.

## Validation
Base: successful 0.8.9 Windows Validation Build #50, commit fcb7998879c779d65ca1053d67245838a95fedcb. This version does not claim Windows validation until the dedicated validation build succeeds. CI is manual during intermediate development.
