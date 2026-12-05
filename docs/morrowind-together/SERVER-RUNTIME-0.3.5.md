# 0.3.5 Server Runtime Validation

The previous full Windows server build and offline executable/config smoke tests passed (47538588562, c1f6c8a).
This branch tests the real dedicated server on loopback with an isolated explicit configuration, minimal Lua fixture, and a real CrabNet probe. It checks Lua API registration, initialization callbacks, data-file callback, two sequential transport-level connections/disconnections, timer-driven shutdown and exit callback. The probe does not send game pre-init, application handshake or gameplay data. It does not validate original CoreScripts, character loading, sync, persistence, or public deployment. No distributable package is created.

Fixes: optional master-client null guard, bounds before reading packet header, corrected BitStream length, return after unexpected pre-init packet, explicit config path, normal peer shutdown and script unloading. The wire protocol remains 12. The fixture runs only on localhost; no original game assets are required. Runtime test results are pending until the new workflow completes.

## Runtime validation fix
Run 47539899923 compiled both executables and passed offline checks but timed out waiting for a Lua print marker. The redirected stdout buffering is a plausible cause, not confirmed. Switch markers to the flushing server logger, wait for the real C++ loop entry, preserve all Lua assertions and connection checks, add startup stage logs and disable console polling for CI. Increase readiness allowance to 30 seconds. This does not bypass the runtime assertions.

## Disconnect-state validation fix
Run 47545034938 passed compilation, Lua initialization, server readiness and the first CrabNet connection. The server logged the first disconnect, but the probe failed with code 5 because it required IS_NOT_CONNECTED. CrabNet's pinned RakPeer::GetConnectionState implementation explicitly returns IS_DISCONNECTED for an inactive retained remote entry. Accept both terminal states, log the actual state, and retain the second connection attempt on the same peer plus the server-side two-connection/two-disconnect assertions. Timer shutdown remains required. A full pass has not yet been confirmed.
