# Morrowind Together 1.0.0 RC2.7 — NPC Animation & Physics Stability

Internal stabilization candidate based on RC2.6 (d5fdfda78a9348ebbed97b61d023f8feed67a19c). OpenMW 0.51.0, original launcher and network protocol 52 are retained. Use matching RC2.7 client/server builds for validation.

- The presentation timeline now retains a compatible walk/run/sneak/swim movement group while a stop snapshot's remaining horizontal interpolation exceeds one world unit. Jump, turn and death states are not extended. Interpolation remains bounded and does not extrapolate.
- Smooth changes in locomotion animation speed within the same motion group; reset speed on group or authority change. Extend the locally refreshed replica-motion lease from 300ms to 500ms to tolerate short frame stalls.
- Suppress animation gameplay text keys and animation-ended callbacks for remote NPCs, including dead/scripted replicas. Avoid local jump/fall calculations and discard residual fall height on living replicas.
- Clear remote physics velocity, inertia and standing-platform contact even for inactive replicas. Ignore local incremental world offsets for network-controlled physics actors. Keep absolute network movement through the native world/physics path.
- Mark native initial position adjustment complete on accepted remote motion to avoid delayed ground snapping at handoff. No new collision solver or ground-height prediction.
- Added deterministic stop/death/jump visual-policy cases to the existing NPC timeline self-test. Updated launcher, browser, packaging and manual workflow version labels.

Limitations: no native engine build, self-test execution, or gameplay validation has been performed for RC2.7. Terrain penetration, uneven surfaces, moving platforms, scripted NPC movement, authority release, animation phase alignment and mod-specific behavior require real gameplay tests. The stop policy aligns presentation transitions but does not guarantee foot-plant accuracy. Full simultaneous combat and guest targeting remain unresolved from RC2.6. No publication.
