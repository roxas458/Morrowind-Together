# Morrowind Together 0.9.4 — Save & Session Stability

## World storage
- Startup validates primary, backup, temporary and backup-temporary generations against the existing identity, format, checksum and record validation. Incompatible generations refuse startup or overwrite, including when a valid primary exists.
- Recovery priority: valid primary, valid backup, valid .tmp, valid .bak.tmp. Only when no committed generation is valid may a verified staged file be promoted by same-directory rename. A valid primary or backup takes precedence over an uncommitted candidate even if the candidate is newer. All missing files mean a new world; otherwise absence of any valid generation is an explicit startup error.
- Saving preserves a sole verified staged generation until startup recovery. An invalid partial temporary write on an otherwise empty save path can be retried by the running server. A sole verified staged generation after a failed rename may require a restart to recover; no unsafe overwrite is attempted.
- Failed autosave attempts retain dirty state and retry after five seconds, measured from completion. Successful checks retain the 30-second interval. Final flush still reports a nonzero exit status on failure.

## Session lifecycle
Each successful transport connection increments a local generation counter. A rejected connection does not advance it. The engine detects a transport replacement even if it missed the disconnected frame, clears old native NPC and ground-object replicas and render avatars, and resets binding and publication state. Protocol and disk formats are unchanged.

## Tests
Extended existing world storage self-test with staged recovery, primary/backup precedence, corrupt-file refusal, wrong-identity protection and staged-only overwrite refusal. The live reconnect probe now checks generation advancement across three sessions and a rejected connection. MT_SESSION_GENERATION_OK is mandatory in the Windows runtime script. No tests are disabled.

## Limits
These tests are added but not executed for this revision; full Windows validation remains pending. Save operations remain synchronous and rely on filesystem rename/stream flush, not a power-loss durability guarantee. Up to one autosave interval (or more when writes fail) may be lost after a crash. This is shared-world persistence, not personal inventory or native character save synchronization. No automatic reconnect is introduced. Use one server process per storage path. Wire protocol 48 and MTWORLD1 v2 remain unchanged.
