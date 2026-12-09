# Morrowind Together 0.9.3 — Runtime Performance

## Implemented
- Capture local player appearance, equipment and motion only on a due connected snapshot, not on every rendered frame. The 100 ms publication cadence and immediate cell-change capture remain unchanged.
- Limit temporary native NPC and object binding indexes to static reference keys present in the incoming batch. Empty key sets skip the native cell traversal. Duplicate requested identities still produce ambiguity; existing missing/mismatched handling is preserved. No long-lived native pointers are cached.
- Avoid full NPC migration scans when no complete neighboring source snapshot exists or no eligible destination reference exists. When possible, scan all loaded cells for duplicates of requested identities and retain the original per-actor migration checks.
- Skip ground-item conflict scans when no new generated replica needs spawning. Preserve conflict checks on creation and removal/update of existing replicas. Avoid building a loaded-cell map merely to prune an empty ground-replica registry.
- Keep the 50 ms NPC correction cadence introduced in 0.9.2.
- Log MT_CLIENT_RUNTIME_STATS every 30 seconds and on normal exit: integration passes, mean/max integration work in microseconds, appearance captures, NPC binding passes and object binding passes. Timing includes polling and multiplayer integration, not the full game frame, GPU time or FPS.

## Validation
Exact copies of RuntimeSelection.hpp and RuntimeBudget.hpp were verified against their Git blob hashes and compiled in a standalone Linux C++20 harness with warnings as errors. All four checks passed: range construction, static reference selection, client timing aggregation, and previous server packet budget policy.
Both client runtime probes must now emit MT_CLIENT_RUNTIME_POLICY_OK. Existing NPC/object binding tests additionally compare filtered and unfiltered resolution, including duplicate references, mismatches and missing entries. The graphical engine test requires a nonempty runtime timing report. Full Windows compilation and engine integration tests remain pending.

## Limits
No quantified FPS, RAM or CPU improvement is claimed; benchmark the actual game with representative mods and busy cells. No renderer settings, physics, gameplay rules, network packet formats, protocol 48 or MTWORLD1 storage v2 changed. This is a targeted reduction of unnecessary client integration work, not a general OpenMW optimization or measured performance release.
