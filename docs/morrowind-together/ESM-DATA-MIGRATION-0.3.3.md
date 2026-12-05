# 0.3.3 ESM Data Migration
Protocol 12 (not compatible with 10 or 11). Windows validation for 0.3.2 failed with MSVC errors in esmcommon.hpp consistent with Windows min/max macros; add NOMINMAX to the transport and server protocol targets.
- Field-wise stats codec for current float-based player and NPC stats; bounds on indexed updates.
- ActiveEffect codec supports record ID arguments and modern effect fields. RefNum-valued summon arguments are deliberately rejected until reference authority exists.
- Dynamic ESM effect list migrated to IndexedENAMstruct::mData and indexes reconstructed. Container item IDs converted to RefId.
- New standalone tests cover field codecs (stat and active effect field fixtures, actual ESM ENAM type; the full server instantiates the same active-effect codec).
- Not covered: full server, game client, actual spell application, complete dynamic record migration, legacy Lua integer effect API (partially adapted in the follow-up commit), save state, generated reference authority and full packet handler validation.
No playable binary is published. Only the transport test workflow is targeted here.
