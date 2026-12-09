# Morrowind Together 0.9.5 — Gameplay Compatibility

## Item synchronization
- Expand the existing quantity-based ground-item and deterministic container policy to ordinary non-skill books and unenchanted clothing. Original base-record lookup, script, Lua attachment, enchantment, charge, ownership, soul, custom-data and dynamic-record restrictions remain in effect. Books with skill gains and all scrolls remain excluded; armor, weapons and lights remain excluded.
- Ground capture, generated replica creation, static quantity reconciliation and container reconciliation use the existing shared eligibility check. World pickup authority recognizes the new categories; ordinary book reading itself remains local, and the native take action and inventory pickup path still enforce authority.
- No new item transfers, remote reading, enchantment or skill grants are introduced. Only eligible quantities and existing transforms are synchronized.
- Native door reconciliation now also refuses Lua-scripted and content-deleted doors. Exact journal INFO resolution refuses duplicate matching IDs instead of accepting the first match.

## Compatibility
Wire packet layouts are unchanged, but TES3MP protocol is raised to 49 because protocol-48 clients do not enforce the same item eligibility and pickup authority. Update server and every client together. MTWORLD1 storage version 2 is unchanged. The policy operates on loaded ESM3 records rather than hardcoded expansion item IDs.

## Regression tests
The client probe includes compile-time item-category and book eligibility assertions and a ground-item/container codec and quantity-delta test using ordinary book/clothing fixture IDs. Both player probes must emit MT_GAMEPLAY_COMPATIBILITY_OK. The fixtures test policy and codec, not actual native ESM records; all previous validations remain required.

## Limits
No complete native playthrough, Tribunal/Bloodmoon compatibility certification, script replication, synchronized trading or automatic quest progression is claimed. Native tests with actual eligible and excluded books/clothing, scripted doors and expansion data are still needed. Windows validation has not been run on this branch. Existing personal inventory and quest restrictions remain unchanged.
