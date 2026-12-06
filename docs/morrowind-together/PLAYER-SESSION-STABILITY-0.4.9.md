# Player Session Stability — 0.4.9

Base: 0.4.8 (Windows validation run 47647486750).
Wire protocol remains 20; no packet formats change.

- All failed connection attempts and transport loss paths use a complete, idempotent client reset. The last successful connection settings are retained for explicit retry.
- Packet storage is freed before destroying its owning transport.
- The regular game loop continues offline, clears the remote view through the empty snapshot map, suppresses publishing and restarts publication timers upon reconnect. Validation mode still fails on unexpected disconnection.
- Console commands: `/mt disconnect` and `/mt reconnect`. Reconnect is a bounded synchronous handshake (up to eight seconds plus transport shutdown); no automatic reconnect or persistent server-side character save is implied.
- The existing server disconnect notification / transport-loss cleanup and the existing A/B regression checks remain in place.
- Role C exercises three connections using one ClientSession object, idempotent disconnect, failed checksum admission and retry, fresh inventory/statistics revisions, fresh chat echo, one self roster entry and empty remote caches.
- Network is still loopback only. No NPC synchronization or Internet discovery in this release. A real abrupt loss and GUI reconnect must additionally be tested on a device.

Windows validation: pending.
