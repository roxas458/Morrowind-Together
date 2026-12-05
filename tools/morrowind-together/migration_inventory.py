#!/usr/bin/env python3
"""Read-only inventory of legacy TES3MP and target OpenMW changes."""
import argparse
import json
import subprocess
import sys
from pathlib import PurePosixPath


def git(*args):
    result = subprocess.run(
        ["git", *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False
    )
    if result.returncode:
        raise RuntimeError(result.stderr.decode("utf-8", errors="replace").strip()
                           or f"git exited with {result.returncode}")
    return result.stdout


def resolve(ref):
    return git("rev-parse", "--verify", "--end-of-options", ref + "^{commit}").decode().strip()


def changed(base, head):
    raw = git("diff", "--name-only", "--no-renames", "-z", base, head, "--")
    return {p.decode("utf-8", errors="surrogateescape") for p in raw.split(b"\0") if p}


def category(path):
    if path.startswith(("components/openmw-mp/", "apps/openmw-mp/")):
        return "shared-network-or-server"
    if path.startswith("apps/openmw/"):
        return "client-engine"
    if path.startswith("files/tes3mp/"):
        return "network-resources"
    if PurePosixPath(path).name == "CMakeLists.txt" or path.startswith("cmake/"):
        return "build"
    return "other"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("legacy", help="Original TES3MP ref")
    parser.add_argument("target", help="Stable upstream OpenMW ref")
    args = parser.parse_args()
    try:
        legacy, target = resolve(args.legacy), resolve(args.target)
        bases = git("merge-base", "--all", legacy, target).decode().splitlines()
        if len(bases) != 1:
            raise RuntimeError("Expected one common merge base; inspect ancestry manually")
        base = bases[0]
        left, right = changed(base, legacy), changed(base, target)
        overlap = left & right
        grouped = {}
        for path in sorted(left):
            grouped.setdefault(category(path), []).append(path)
        report = {
            "legacy": legacy,
            "target": target,
            "common_base": base,
            "legacy_changed_count": len(left),
            "upstream_changed_count": len(right),
            "review_overlap_count": len(overlap),
            "legacy_paths_by_category": grouped,
            "review_overlap_paths": sorted(overlap),
            "legacy_only_paths": sorted(left - right),
            "upstream_only_paths": sorted(right - left),
        }
        print(json.dumps(report, indent=2, ensure_ascii=True))
        return 0
    except (RuntimeError, OSError) as exc:
        print(f"Inventory failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
