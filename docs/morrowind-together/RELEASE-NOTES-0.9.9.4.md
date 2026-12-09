# 0.9.9.4 — Multiplayer Mod Manager

- Reuse OpenMW Data Files for actual plugin activation, ordering, profile creation, cloning and switching. The multiplayer window shows the active content profile and provides an Edit mods / profiles shortcut to Data Files. No second independent plugin selection is introduced.
- New Qt mod manager displays ordered enabled content and CRC32, imports/exports the existing ordered JSON manifest, and compares local files to actual server-side pre-init requirements via the private MTB1 discovery socket.
- The server sends bounded individual requirement rows, including accepted checksum alternatives, protocol, exact build and enforcement flag. The client checks source address/port, nonce, bounds, row completeness and duplicate names. No paths or game files are transferred.
- Reports missing/not-enabled, extra, wrong-order and CRC32-mismatched files. Case-insensitive name matching follows the native handshake; exact browser profile identity remains stricter. The browser has an Inspect server mods action even when content differs.
- Before graphical join, check the selected server's live requirements. Known build mismatches or enforced content mismatches block that attempt. Unreachable discovery or disabled enforcement requires explicit confirmation to fall back to the existing game connection check. Cancel aborts the join.
- Preserve the native gameplay handshake, protocol 49, MTWORLD1 v2, server management, legacy direct connect and all previous tests. Add parser/diff regression cases and actual two-entry live Qt comparison tests.

This is content-list compatibility, not a guarantee of script, Lua, texture, BSA, gameplay or quest synchronization. No automatic download, installation or activation of mods is performed. Importing a manifest is an offline comparison, not a live check. The live requirements query is unauthenticated private metadata, not a security guarantee or a replacement for the game handshake. If requirements change while fetching, a complete stable snapshot is not guaranteed. Local checksums are recalculated when opening the manager or joining; large files may take time. Private discovery must be reachable for live checks.

No Windows build or real gameplay test has been performed for this update. Manual-only GitHub Actions remains configured.
