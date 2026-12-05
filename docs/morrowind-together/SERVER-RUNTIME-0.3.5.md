# 0.3.5 Server Runtime Validation

The previous full Windows server build and offline executable/config smoke tests passed (47538588562, c1f6c8a).
This branch tests the real dedicated server on loopback with an isolated explicit configuration, minimal Lua fixture, and a real CrabNet probe. It checks Lua API registration, initialization callbacks, data-file callback, two sequential transport-level connections/disconnections, timer-driven shutdown and exit callback. The probe does not send game pre-init, application handshake or gameplay data. It does not validate original CoreScripts, character loading, sync, persistence, or public deployment. No distributable package is created.

Fixes: optional master-client null guard, bounds before reading packet header, corrected BitStream length, return after unexpected pre-init packet, explicit config path, normal peer shutdown and script unloading. The wire protocol remains 12. The fixture runs only on localhost; no original game assets are required. Runtime test results are pending until the new workflow completes.
