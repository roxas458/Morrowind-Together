# 0.3.2 Protocol Compatibility

Previous Windows transport CI (47533136868) passed. This checkpoint introduces protocol 11, deliberately incompatible with TES3MP 0.8.1 protocol 10. Legacy packet IDs are retained, but RefId and cell payload layouts changed. No public compatibility claim is made.

- Explicit RefId codec: empty, bounded string (1024 bytes), ESM3 exterior coordinate pair and indexed record. Generated and ESM4 FormId are rejected until identity authority is designed. Never use RefId::serialize()/deserialize() on the wire (process-local storage).
- Cell codec serializes flags, grid coordinates and name; reconstructs the modern cell ID on receive. Seven packet source files now use it. Cell name still follows the existing bounded/truncating string codec.
- Primitive read failures invalidate the packet; this does not prove that every legacy packet handler honors validity or bounds its collections.
- Added real upstream RefId round-trip and malformed-input tests to Windows transport CI. This CI does not compile CellCodec or full server.

Remaining blockers: legacy active-spell, dynamic-record, stats, scripting and other ESM structures need real porting; all packet handlers require validation before networking is exposed. Client hooks are still not integrated. No full server or game executable is produced at this checkpoint.
