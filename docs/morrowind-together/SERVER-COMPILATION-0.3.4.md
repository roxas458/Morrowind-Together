# 0.3.4 Server Compilation

0.3.3 transport tests passed (run 47535584705). This branch adds a dedicated Windows x64 CI target for the actual migrated original TES3MP server, not a mock executable. Uses the OpenMW 0.51.0 pinned dependencies and original TES3MP CrabNet revision. Unrelated upstream push builds are skipped on this branch only.

Changes: old string utilities forwarding, legacy script class/race/head/hair/spell IDs, retained legacy skill/attribute names, bounds corrections, reconstructed cell identity, pre-init null/read guards, and server-only build configuration.

The new workflow configures the whole component dependency graph with optional engine apps disabled, builds and links tes3mp-server, then attempts --version and --check-config. Those tests are offline and do not start a multiplayer session. Build logs are uploaded even on failure. No distributable artifact is uploaded; the server must be validated before distribution.

Known limitations: many old dynamic-record Lua functions, packet handlers, engine types, client hooks and scripts may still need migration. Full compilation has not yet been confirmed, and no server runtime or game connection has been tested. Protocol stays 12; these changes do not claim new wire compatibility.
