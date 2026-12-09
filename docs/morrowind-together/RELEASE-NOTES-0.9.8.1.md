# 0.9.8.1 — Remote Connection & LAN Support

Baseline: 0.9.8 Windows validation #52 succeeded, including the archive and extracted graphical test:
https://github.com/roxas458/Morrowind-Together/actions/runs/48214444254

Changes:
- Add --mt-server-address with strict numeric IPv4 validation. Default 127.0.0.1 retains prior local behavior. Remote client binds an ephemeral port on IPv4 wildcard so the OS can route to the selected host.
- Retain the last successful IPv4/port across reconnects; show it in /mt status. Failed connection attempts must not replace that destination.
- Add --bind-address to the profile generator, and optional server IPv4 to start-client.cmd. The server listens only on the explicitly selected adapter. Master-server registration stays disabled.
- Preserve protocol 49 and storage v2. Exact build equality is still required.
- Windows CI keeps the existing loopback regression suite, and changes the long-session test to a real non-loopback IPv4 assigned to the runner. Five guest admissions and four reconnects must target the same endpoint, including negative address checks. Graphical runtime verifies the engine's address option on loopback. This tests a single PC, not actual Radmin VPN or network latency.
- Create a new Windows x64 candidate archive only after all mandatory checks succeed.

No public hosting, password-enabled client handshake, hostname/IPv6 support, or actual two-computer playthrough is certified. Restrict testing to a trusted private LAN/VPN. No commercial game files are distributed.
