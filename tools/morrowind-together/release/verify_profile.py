"""Compare your local ordered content files with a host's manifest.json."""
import argparse
import json
from pathlib import Path
import zlib

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("content", nargs="+", type=Path, help="Local enabled files in actual load order")
    args = parser.parse_args()
    try:
        expected = json.loads(args.manifest.read_text(encoding="utf-8"))
        if not isinstance(expected, list) or not 1 <= len(expected) <= 1000:
            raise ValueError("Invalid manifest entry count")
        seen = set()
        for entry in expected:
            if (not isinstance(entry, list) or len(entry) != 2 or not isinstance(entry[0], str)
                    or not entry[0] or len(entry[0]) > 256 or Path(entry[0]).name != entry[0]
                    or type(entry[1]) is not int or not 0 <= entry[1] <= 0xffffffff
                    or entry[0].casefold() in seen):
                raise ValueError("Invalid or duplicate manifest entry")
            seen.add(entry[0].casefold())
        if len(args.content) != len(expected):
            raise ValueError(f"Content count mismatch: host={len(expected)}, local={len(args.content)}")
        ok = True
        for index, (path, (name, expected_crc)) in enumerate(zip(args.content, expected), 1):
            if path.name != name:
                print(f"Slot {index}: expected {name!r}, found {path.name!r}")
                ok = False
                continue
            crc = 0
            with path.open("rb") as stream:
                while chunk := stream.read(1024 * 1024):
                    crc = zlib.crc32(chunk, crc)
            if crc != expected_crc:
                print(f"Slot {index}: {name!r} CRC mismatch: expected {expected_crc}, found {crc}")
                ok = False
        if not ok:
            return 2
        print(f"MT_CONTENT_PROFILE_OK files={len(expected)}")
        return 0
    except (OSError, ValueError, UnicodeError) as error:
        print(f"Content profile verification failed: {error}")
        return 1

if __name__ == "__main__":
    raise SystemExit(main())
