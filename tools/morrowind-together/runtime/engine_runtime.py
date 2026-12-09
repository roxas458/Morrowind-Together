"""Real OpenMW menu/render-loop smoke test using the upstream example-suite.

No commercial game files. Both executables must be built from the same commit.
Run from an environment with the OpenMW runtime DLLs and OSG plugins available.
"""
import argparse
import json
import re
from pathlib import Path
import shutil
import subprocess
import struct
import time
import zlib

def write_equipment_fixture(path):
    # Standard TES3 v1.3 plugin: one script-free shirt record with no external assets.
    # This tests the real equipped-slot and model lifecycle, not mesh appearance.
    def sub(tag, payload):
        return struct.pack("<4sI", tag, len(payload)) + payload

    def record(tag, payload):
        return struct.pack("<4sIII", tag, len(payload), 0, 0) + payload

    header = struct.pack("<fi32s256si", 1.3, 0, b"Morrowind Together CI",
                         b"Generated cosmetic slot test; no commercial assets", 1)
    shirt = (sub(b"NAME", b"mt_ci_equipment_shirt\x00")
             + sub(b"MODL", b"\x00")
             + sub(b"FNAM", b"MT CI test shirt\x00")
             + sub(b"CTDT", struct.pack("<ifHH", 2, 1.0, 1, 0)))
    path.write_bytes(record(b"TES3", sub(b"HEDR", header)) + record(b"CLOT", shirt))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--suite", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--debugger", type=Path, help="optional x64 cdb for a second run after access violation")
    args = parser.parse_args()
    build, suite, work = (p.resolve() for p in (args.build, args.suite, args.work))
    work.mkdir(parents=True, exist_ok=True)
    config, userdata, plugin = work / "config", work / "userdata", work / "server"
    for folder in (config, userdata, userdata / "data", plugin / "scripts", plugin / "data"):
        folder.mkdir(parents=True, exist_ok=True)

    def exe(name):
        matches = list(build.rglob(name))
        if not matches:
            raise RuntimeError(f"Missing executable: {name}")
        return matches[0]
    client, server = exe("tes3mp.exe"), exe("tes3mp-server.exe")
    for required in ("defaults.bin", "openmw.cfg", "resources/version"):
        if not (build / required).is_file():
            raise RuntimeError(f"Missing OpenMW runtime resource: {required}")
    content = [suite / item for item in (
        "game_template/data/template.omwgame",
        "example_animated_creature/data/landracer.omwaddon",
        "the_hub/data/the_hub.omwaddon",
        "integration_tests/data/mwscript.omwaddon",
    )]
    fixture = userdata / "data" / "mt_equipment_fixture.esp"
    write_equipment_fixture(fixture)
    content.append(fixture)
    data_dirs = [p.parent for p in content[:-1]] + [suite / "example_static_props/data"]
    for p in content:
        if not p.is_file():
            raise RuntimeError(f"Missing example-suite content: {p}")
    for p in data_dirs:
        if not p.is_dir():
            raise RuntimeError(f"Missing example-suite data dir: {p}")

    def quoted(p):
        return '"' + p.as_posix() + '"'
    cfg = ['data=' + quoted(p) for p in data_dirs]
    cfg += ['content=' + p.name for p in content]
    # Match the upstream integration fixture's fallback settings.
    cfg += ['fallback=Water_RippleFrameCount,4', 'fallback=Inventory_DirectionalDiffuseR,0.5',
            'fallback=Level_Up_Level2,something']
    cfg += ['data-local=' + quoted(userdata / "data"), 'user-data=' + quoted(userdata),
            'resources=' + quoted(build / "resources")]
    (config / "openmw.cfg").write_text("\n".join(cfg) + "\n", encoding="utf-8")
    shutil.copyfile(suite / "settings.cfg", config / "settings.cfg")
    with (config / "settings.cfg").open("a", encoding="utf-8") as f:
        f.write("\n[Video]\nresolution x = 640\nresolution y = 480\nframerate limit = 60\nwindow mode = 2\nantialiasing = 0\n[Camera]\nreverse z = false\n[Physics]\nasync num threads = 0\n[Lua]\nlua num threads = 0\n")
    requirements = []
    manifest_lines = []
    for p in content:
        crc = 0
        with p.open("rb") as f:
            while chunk := f.read(65536):
                crc = zlib.crc32(chunk, crc)
        requirements.append(f"    tes3mp.AddDataFileRequirement({json.dumps(p.name)}, \"{crc}\")")
        manifest_lines.append(f"{p.name}\t{crc}")
    manifest_path = work / "manifest.tsv"
    manifest_path.write_text("\n".join(manifest_lines) + "\n", encoding="utf-8")
    script = """function OnRequestDataFileList()
""" + "\n".join(requirements) + """
end
function OnServerPostInit()
    tes3mp.LogMessage(1, "MT_GRAPHICS_SERVER_READY")
    tes3mp.StartTimer(tes3mp.CreateTimer("Timeout", 150000))
end
function Timeout()
    tes3mp.LogMessage(3, "MT_GRAPHICS_SERVER_TIMEOUT")
    tes3mp.StopServer(1)
end
local disconnects = 0
function OnPlayerDisconnect(pid)
    disconnects = disconnects + 1
    tes3mp.LogMessage(1, "MT_GRAPHICS_CLIENT_DISCONNECTED")
    if disconnects == 2 then tes3mp.StopServer(0) end
end
function OnServerExit(isError)
    tes3mp.LogMessage(1, "MT_GRAPHICS_SERVER_EXIT")
end
function OnServerScriptCrash(message)
    tes3mp.LogMessage(3, "MT_GRAPHICS_SCRIPT_CRASH " .. tostring(message))
end
"""
    (plugin / "scripts/graphics.lua").write_text(script, encoding="utf-8")
    server_cfg = work / "server.cfg"
    server_cfg.write_text(
        "[General]\nlocalAddress = 127.0.0.1\nport = 35676\nmaximumPlayers = 4\n"
        "hostname = MT graphics validation\nlogLevel = 0\npassword =\n"
        "[Plugins]\nhome = " + plugin.as_posix() + "\nplugins = graphics.lua\n"
        "[MasterServer]\nenabled = false\naddress = localhost\nport = 25561\nrate = 10000\n",
        encoding="utf-8")
    server_log, client_log = work / "server.log", work / "client.log"
    peer_log = work / "render-peer.log"
    peer = None

    def read(path):
        return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""
    with server_log.open("wb") as out:
        proc = subprocess.Popen([str(server), "--no-logs", "--headless", "--config", str(server_cfg)],
                                cwd=build, stdout=out, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 15
            while "MT_GRAPHICS_SERVER_READY" not in read(server_log):
                if proc.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError("Graphics test server did not start")
                time.sleep(0.1)
            with peer_log.open("wb") as peer_out:
                peer = subprocess.Popen([str(client), "--mt-render-peer", "35676", str(manifest_path)],
                                        cwd=build, stdout=peer_out, stderr=subprocess.STDOUT)
            with client_log.open("wb") as out_client:
                client_args = [str(client), "--replace=config", "--config", str(config), "--resources",
                               str(build / "resources"), "--no-grab", "--no-sound",
                               "--mt-server-address", "127.0.0.1", "--mt-session-port", "35676", "--mt-player-name", "GraphicsProbe",
                               "--mt-runtime-frames", "60", "--mt-runtime-remote"]
                engine = subprocess.Popen(client_args, cwd=build, stdout=out_client,
                                          stderr=subprocess.STDOUT)
                try:
                    deadline = time.monotonic() + 120
                    while engine.poll() is None:
                        if peer.poll() is not None and peer.returncode != 0:
                            raise RuntimeError(f"Render peer failed: {peer.returncode}")
                        logs = read(client_log) + "\n" + read(config / "openmw.log")
                        # Distinguish an engine connection failure from a later peer timeout.
                        failed = re.search(r"MT_ENGINE_CONNECTION_FAILED (\d+): ([^\r\n]*)", logs)
                        if failed:
                            raise RuntimeError(f"Graphical client connection failed: {failed.group(1)} ({failed.group(2)})")
                        if "MT_EQUIPMENT_FIXTURE_ERROR" in logs:
                            raise RuntimeError("Engine failed preparing the required equipment fixture")
                        if re.search(r"OpenGL Renderer:\s*GDI Generic", logs, re.I):
                            raise RuntimeError("Graphics environment is using Microsoft GDI Generic instead of a suitable OpenGL implementation")
                        if re.search(r"OpenGL Version:\s*1\.", logs):
                            raise RuntimeError("Graphics environment exposes only OpenGL 1.x")
                        if time.monotonic() >= deadline:
                            raise RuntimeError("Graphical client did not finish in 120 seconds")
                        time.sleep(0.1)
                    logs = read(client_log) + "\n" + read(config / "openmw.log")
                    if "MT_ENGINE_CONNECTION_FAILED " in logs:
                        raise RuntimeError("Graphical client reported a connection failure before exit")
                    if engine.returncode != 0:
                        if engine.returncode & 0xFFFFFFFF == 0xC0000005 and args.debugger and args.debugger.is_file():
                            # Keep the original result failed; this rerun only collects a stack trace.
                            debug_log = work / "client-debugger.log"
                            commands = work / "debugger.txt"
                            commands.write_text('sxd -c2 ".ecxr; kv; lm; q" av\ng\n', encoding="ascii")
                            with debug_log.open("wb") as dbg:
                                try:
                                    subprocess.run([str(args.debugger), "-o", "-G", "-cf", str(commands),
                                                    "-y", str(build), *client_args], cwd=build,
                                                   stdout=dbg, stderr=subprocess.STDOUT, timeout=60)
                                except subprocess.TimeoutExpired:
                                    print("Debugger diagnostic timed out")
                            print(read(debug_log)[-24000:])
                        raise RuntimeError(f"Graphical client exit code {engine.returncode}")
                finally:
                    if engine.poll() is None:
                        engine.kill()
                        engine.wait()
            if peer.wait(timeout=10) != 0 or "MT_RENDER_PEER_SAW_ENGINE" not in read(peer_log):
                raise RuntimeError("Render peer did not receive engine snapshot")
            if proc.wait(timeout=15) != 0:
                raise RuntimeError(f"Graphics server exit code {proc.returncode}")
            logs = read(client_log) + "\n" + read(config / "openmw.log")
            if not re.search(r"OpenGL Version:\s*[2-9]\.", logs):
                raise RuntimeError("No compatible OpenGL version confirmed by engine log")
            for marker in ("MT_ENGINE_RESOURCES_READY", "MT_ENGINE_SESSION_READY",
                           "MT_ENGINE_FRAMES_OK ", "MT_ENGINE_SESSION_CLOSED",
                           "MT_REMOTE_AVATAR_SPAWN", "MT_REMOTE_AVATAR_MOVE", "MT_REMOTE_AVATAR_REMOVE",
                           "MT_REMOTE_NATIVE_APPEARANCE", "MT_REMOTE_ANIMATION_ADVANCED",
                           "MT_EQUIPMENT_FIXTURE_READY", "MT_REMOTE_EQUIPMENT_ADDED", "MT_REMOTE_EQUIPMENT_REMOVED",
                           "MT_CELL_INTERIOR_HIDE", "MT_CELL_INTERIOR_RETURN", "MT_CELL_NEIGHBOR_VISIBLE",
                           "MT_CELL_UNLOADED_HIDE", "MT_CELL_EXTERIOR_RETURN"):
                if marker not in logs:
                    raise RuntimeError(f"Missing engine marker: {marker}")
            if "MT_UI_STATE Shared world received - cooperative session ready" not in logs:
                raise RuntimeError("Missing cooperative readiness UI transition")
            if not re.search(r"MT_CLIENT_RUNTIME_STATS passes=[1-9]\d* meanWorkUs=\d+ maxWorkUs=\d+", logs):
                raise RuntimeError("Missing client runtime timing evidence")
            if not any(int(n) >= 60 for n in re.findall(r"MT_ENGINE_FRAMES_OK (\d+)", logs)):
                raise RuntimeError("Fewer than 60 completed frames")
            logs = read(server_log)
            for marker in ("MT_SERVER_HANDSHAKE_OK", "MT_GRAPHICS_CLIENT_DISCONNECTED",
                           "MT_GRAPHICS_SERVER_EXIT"):
                if marker not in logs:
                    raise RuntimeError(f"Missing server marker: {marker}")
            if logs.count("MT_SERVER_HANDSHAKE_OK") != 2 or logs.count("MT_PLAYER_SNAPSHOT_JOIN") != 2 or logs.count("MT_PLAYER_SNAPSHOT_LEAVE") != 2 or "MT_GRAPHICS_SCRIPT_CRASH" in logs:
                raise RuntimeError("Unexpected handshake count or server script crash")
            print("MT_GRAPHICAL_RUNTIME_VALIDATION_PASSED")
        finally:
            if peer is not None and peer.poll() is None:
                peer.kill()
                peer.wait()
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            for path in (server_log, client_log, peer_log, config / "openmw.log"):
                print(f"--- {path.name} ---")
                print(read(path)[-24000:])

if __name__ == "__main__":
    main()
