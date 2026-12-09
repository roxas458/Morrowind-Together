# Morrowind Together 0.9.2 — Player & NPC Interpolation

## Player presentation
Remote avatars now interpolate from their visible pose to the latest authoritative pose over an arrival-adaptive 65–150 ms segment (initial estimate 100 ms). Arrival timing is estimated locally from render updates, not from synchronized clocks. Identical heartbeat targets do not restart an active segment; older sequence numbers cannot rewind the pose. Large corrections over 1024 world units snap immediately, and separate coordinate spaces reset or recreate the render entry. Exterior grid crossings in one worldspace can remain smooth. No extrapolation or prediction; the authoritative snapshot is unchanged.

## NPC presentation
Native NPC correction runs on a 50 ms scheduled cadence instead of 100 ms, using actual bounded elapsed time and the existing exponential correction. Identity, cell, freshness, authority and lifecycle checks remain in place. The existing native world move/rotate APIs remain the only correction path. More frequent binding passes may increase CPU cost and must be profiled in 0.9.3.

## Animation
Remote player animation speed and head/body angles converge smoothly, with shortest-path angular correction. Animation group selection is unchanged; this is not full animation cross-fading. Network packet formats, reliability, protocol 48 and world storage v2 remain unchanged.

## Regression checks
MT_INTERPOLATION_POLICY_OK covers intermediate motion, convergence, short-angle wrapping, stale snapshots, idle heartbeat, long gaps, teleport and coordinate-space reset, and invalid negative frame time. The existing NPC transform test also checks that two 50 ms corrections agree with one 100 ms correction before the near-target snap threshold. Both client probes must pass the interpolation marker in Windows runtime validation.

## Validation limits
Code is based on 0.9.1 (70f762d72026d3c28c550c8af618658ad27ff8d5). Windows validation remains deferred during intermediate development. No claims of measured visual smoothness, reduced latency or FPS improvement. Native NPC correction is not a timestamped interpolation buffer, and no new native animation blending has been implemented.
