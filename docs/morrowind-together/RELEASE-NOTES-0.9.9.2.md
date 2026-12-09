# 0.9.9.2 — Server Browser & Master Server

- Extend the original Qt 6 OpenMW launcher with a private server browser: real UDP endpoint queries, round-trip delay, live server player count, name, build/protocol and ordered content identity, filtering and selection.
- Discovery is an opt-in server feature, on UDP game port + 1. The game transport remains CrabNet, protocol 49; MTWORLD1 v2 remains unchanged. Discovery failure does not stop Direct Connect.
- Add an optional private master registry, mt_master.py (Python 3 standard library), with periodic registration from the native game server, observed source address, expiry and a bounded endpoint list. Every displayed row requires a direct game-server discovery reply. Registry metadata is not trusted as gameplay authentication.
- Reuse the launcher CRC32 content manifest to compare ordered content identities without creating or changing profiles. Exact build compatibility is required in addition to the protocol.
- Preserve direct connection, offline play, original data files and graphics settings, and existing CI gates. Add packaged native discovery and Qt browser tests.

The upstream TES3MP browser README documents protocol v3 but no open-source master implementation. The legacy MasterClient and its packets remain available in the tree, but are not used by the independent MTB1 private discovery registry. No external service is contacted by default. This is not a public directory or public hosting solution.

LAN broadcast delivery, Radmin VPN across two computers, and the complete gameplay session still require manual tests. No public registration, authenticated directory, NAT traversal or password UI is provided. No real-game test or successful build is claimed before results.
