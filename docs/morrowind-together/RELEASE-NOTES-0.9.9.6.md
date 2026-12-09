# 0.9.9.6 — Launcher UI & UX Polish

- Keep the existing Qt/OpenMW launcher and Data Files workflow. Add a Morrowind-inspired dark bronze / parchment visual theme to the multiplayer screens and main launcher toolbar, with no external assets or new engine dependencies.
- Replace the overcrowded multiplayer dialog with six scrollable tabs: Join, Host, Mods, Saves, Logs, Network. Persistent status and active content profile remain visible. Reopening while a server is running selects Host.
- Join: direct connection, local PC shortcut, server browser. Host: select/create named world, select local IPv4 adapter, edit host settings, start/stop/restart, join own server and copy address. Retain the native managed process and save lock.
- Mods: ordered active files and shortcuts to native Data Files and Multiplayer Mod Manager. No independent second mod activation system. Saves: selected-world display and dated snapshot list, refresh, backup and restore, retaining native validation and locking. Logs: bounded recent output and export. Network: optional private registry configuration.
- Browser: text search, compatible-only and hide-full filters, color and text compatibility states, inspect requirements and copy selected address. Keep exact build and profile compatibility, password restriction and private discovery.
- English/Russian custom multiplayer interface dictionary and persistent language selection; reopen Multiplayer to apply and restart launcher to update toolbar labels. Raw engine diagnostics, standard Qt dialogs and existing upstream OpenMW localization remain separate. Existing ASCII player/server name limitations remain.
- Extend the existing launcher self-test to instantiate the themed six-tab dialog in both languages and exercise tab switching. Existing runtime, profile, browser and snapshot checks retained. No protocol or save format change (49 / MTWORLD1 v2).

No automatic CI or Windows executable generated. Layout and translations have not yet been visually verified in a running Windows build. The theme is scoped rather than replacing upstream graphics/settings/data-file screens. No new gameplay synchronization or public matchmaking is claimed.
