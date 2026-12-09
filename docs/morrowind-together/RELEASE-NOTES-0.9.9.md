# Morrowind Together 0.9.9 — Release Candidate

Validated baseline: 0.9.8.1 Windows run #53, source 0b7aae4e4b8787ef7247e316ab6961305150a64c.
https://github.com/roxas458/Morrowind-Together/actions/runs/48221275292

All mandatory CI stages passed, including non-loopback LAN, five guest rounds (four reconnects), storage, full client/server compilation and extracted graphical runtime. The host reported 960 publication calls, 548 remote updates and 192 world updates. Artifact 16247112049 is available. The automated test used one Windows runner, not two physical computers or Radmin VPN.

## Candidate changes
- Windows ZIP version 0.9.9, release-candidate metadata and SHA256.
- Offline verify_profile.py utility checks actual ordered files against host manifest; reports wrong count, order, filename, CRC or missing files. It does not configure the engine or copy game content.
- Remove attempted passwords from server rejection logs.
- Test the generated server profile from the extracted candidate and require matching content admission plus mismatched-content rejection. Validate the offline utility with positive and negative fixtures.
- Preserve all previous validation stages, protocol 49 and MTWORLD1 v2.

## Release gates
- 0.9.9 build and package validation must complete successfully.
- Real two-computer Radmin/LAN test with matching original content, representative longer session and supported mechanics.
- Clean Windows install, distribution-license/corresponding-source review, and known-issues review before public publication.
- No complete quest or DLC playthrough, encrypted application transport, password-enabled client, or public server safety is claimed. Private testing only; no official stable 1.0 release yet.

Instructions and acceptance checklist: RELEASE-PREPARATION-0.9.9.md.

## Build #54 regression follow-up

Both native executables compiled successfully, but the local player probe timed out: B did not observe offered/selected dialogue choices, then A did not observe B's departure or NPC reclaim. The previous clock-driven choice windows could expire during staggered client admission; the logs prove missed observations, not the precise packet-level cause.

The revised probe waits for both players' presence, chat echoes and local world replay, then exchanges offered choices, selected choice, changed topic and closed dialogue in role-ordered phases. A advances only after B observes and replies to the previous phase. Gameplay timing begins only after the existing dialogue assertions and local acknowledgements are satisfied. The bootstrap has an eight-second deadline; gameplay keeps its original twelve-second deadline. CI deliberately launches the guest 1.5 seconds late and requires both barrier markers as well as all previous assertions. This changes test orchestration, not native dialogue replication or network protocol. Full validation remains pending until the next run passes.

## Build #55 graphical connection follow-up

The revised dialogue test passed for both clients, as did LAN, long-session, archive verification, content checks and generated server validation. The graphical engine initialized its resources and attempted a connection at 11:18:13; eight seconds later the client reported a timeout. The server recorded only the render peer's admission, never the graphical client's arrival. The render peer later returned 34 because no engine snapshot arrived. The underlying transport cause (socket/runner/network) is not established by these logs.

The client now retries a transport-acceptance timeout once with a newly initialized peer/socket after a short delay. It never retries a manifest rejection, protocol/password rejection, or a timeout after transport acceptance; the latter retains error 8. Exhausting both transport attempts returns error 9. The engine logs MT_ENGINE_CONNECTION_FAILED and the graphics harness fails immediately on this marker rather than waiting for the secondary render-peer timeout. The render peer also logs its observed state on timeout. All prior graphical and network success requirements remain mandatory. A new complete CI run is required; this is a bounded recovery change, not proof of the underlying cause or of a successful fix.
