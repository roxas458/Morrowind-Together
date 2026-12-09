"""Create an isolated loopback test-server profile from your own ordered ESM/ESP files."""
import argparse
import hashlib
import ipaddress
import json
from pathlib import Path
import zlib

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("content", nargs="+", type=Path, help="Local content files in client load order")
    parser.add_argument("--profile", default="local-profile", help="New folder name inside the package")
    parser.add_argument("--bind-address", default="127.0.0.1", help="IPv4 of your trusted LAN/VPN adapter; defaults to loopback")
    args = parser.parse_args()
    try:
        address = ipaddress.IPv4Address(args.bind_address)
        if address.packed[0] == 0 or address.packed[0] >= 224:
            raise ValueError("not a unicast IPv4 address")
    except ValueError:
        parser.error("Use an explicit unicast IPv4 adapter address; never 0.0.0.0")
    if not args.profile or not all(c.isascii() and (c.isalnum() or c in "_-") for c in args.profile):
        parser.error("Use an ASCII folder name (letters, digits, underscore or hyphen)")
    root = Path(__file__).resolve().parent
    # Packaged optional utilities live in tools/, but profiles still belong
    # beside the game and server executables. Retain the old layout as fallback.
    if root.name == "tools" and (root.parent / "tes3mp-server.exe").is_file():
        root = root.parent
    profile = root / args.profile
    if profile.exists():
        parser.error("Profile already exists; choose a different name. Existing saves are not overwritten.")
    entries = []
    seen = set()
    for path in args.content:
        name = path.name
        if not path.is_file() or path.suffix.lower() not in (".esm", ".esp", ".omwgame", ".omwaddon", ".omwscripts"):
            parser.error(f"Missing or unsupported content file: {path}")
        if not name or len(name) > 256 or any(ord(c) < 32 or ord(c) > 126 for c in name) or name.lower() == "builtin.omwscripts":
            parser.error(f"Unsupported filename: {name}")
        if name.casefold() in seen:
            parser.error(f"Duplicate content filename: {name}")
        seen.add(name.casefold())
        crc = 0
        with path.open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                crc = zlib.crc32(chunk, crc)
        entries.append((name, crc))
    if len(entries) > 1000:
        parser.error("At most 1000 content files")
    serialized = json.dumps(entries, separators=(",", ":"), ensure_ascii=True)
    identity = "mt-" + hashlib.sha256(serialized.encode("ascii")).hexdigest()
    profile.mkdir()
    scripts = profile / "server" / "scripts"
    scripts.mkdir(parents=True)
    (profile / "server" / "data").mkdir()
    lua = ["function OnRequestDataFileList()"]
    for name, crc in entries:
        lua.append(f"    tes3mp.AddDataFileRequirement({json.dumps(name)}, \"{crc}\")")
    lua += ["end", "function OnServerPostInit()", '    tes3mp.LogMessage(1, "MT_LOCAL_SERVER_READY")', "end"]
    (scripts / "local.lua").write_text("\n".join(lua) + "\n", encoding="ascii")
    (profile / "server.cfg").write_text(
        f"[General]\nlocalAddress = {address}\nport = 25565\nmaximumPlayers = 4\n"
        "hostname = Morrowind Together local test\nlogLevel = 1\npassword =\n"
        f"[Plugins]\nhome = ./{args.profile}/server\nplugins = local.lua\n"
        "[MasterServer]\nenabled = false\naddress = localhost\nport = 25561\nrate = 10000\n",
        encoding="ascii")
    (profile / "manifest.json").write_text(serialized + "\n", encoding="ascii")
    (profile / "start-server.cmd").write_text(
        '@echo off\ncd /d "%~dp0.."\n'
        f'tes3mp-server.exe --config "{args.profile}/server.cfg" --world-save "{args.profile}/world.mtw" --world-save-id {identity}\n'
        'pause\n', encoding="ascii")
    print(f"Created {profile}. Start start-server.cmd. Use matching ordered content in both clients.")
    print(f"Server bind address: {address}:25565. Use only a trusted private LAN/VPN; no public exposure.")
    print("No commercial content copied. Stop the server normally before backing up saves.")

if __name__ == "__main__":
    main()
