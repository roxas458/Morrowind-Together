"""Verify the extracted native discovery server, private registry and Qt browser together."""
import argparse
import hashlib
import json
import zlib
from pathlib import Path
import socket
import subprocess
import sys
import time

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    args = parser.parse_args()
    package, work = args.package.resolve(), args.work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    fixture = work / "MT-browser.esm"
    fixture.write_bytes(b"123456789")
    second = work / "MT-browser-addon.esp"
    second.write_bytes(b"mod fixture")
    subprocess.run([sys.executable, str(package / "tools" / "prepare_local.py"), str(fixture), str(second),
                    "--profile", "browser-test"], cwd=package, check=True, timeout=30)
    profile = package / "browser-test"
    identity = "mt-" + hashlib.sha256((profile / "manifest.json").read_bytes().strip()).hexdigest()
    script = profile / "server/scripts/local.lua"
    with script.open("a", encoding="ascii") as stream:
        stream.write("\nlocal ready = OnServerPostInit\n"
                     "function OnServerPostInit()\n"
                     "    ready()\n"
                     "    tes3mp.StartTimer(tes3mp.CreateTimer(\"BrowserStop\", 45000))\n"
                     "end\n"
                     "function BrowserStop() tes3mp.StopServer(0) end\n")
    ip, port, master_port = "127.0.0.1", 25565, 25561
    nonce = b"0123456789abcdef"
    with (work / "master.log").open("wb") as ml, (work / "server.log").open("wb") as sl:
        master = subprocess.Popen([sys.executable, str(package / "tools" / "mt_master.py"),
                                   "--bind", ip, "--port", str(master_port)], cwd=package,
                                  stdout=ml, stderr=subprocess.STDOUT)
        server = None
        try:
            def wait_log(proc, path, marker):
                deadline = time.monotonic() + 15
                while marker not in path.read_text(encoding="utf-8", errors="replace"):
                    if proc.poll() is not None or time.monotonic() >= deadline:
                        raise RuntimeError(f"Missing startup marker {marker}")
                    time.sleep(.1)
            wait_log(master, work / "master.log", "MT_MASTER_READY")
            server = subprocess.Popen([str(package / "tes3mp-server.exe"), "--headless", "--no-logs",
                                       "--config", str(profile / "server.cfg"), "--world-save-id", identity,
                                       "--world-save", str(profile / "world.mtw"), "--mt-discovery",
                                       "--mt-master-address", ip, "--mt-master-port", str(master_port)],
                                      cwd=package, stdout=sl, stderr=subprocess.STDOUT)
            wait_log(server, work / "server.log", "MT_DISCOVERY_READY")
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                sock.bind((ip,0))
                sock.settimeout(1)
                def query(message, target):
                    sock.sendto(message, target)
                    data, source = sock.recvfrom(2048)
                    if source != target:
                        raise RuntimeError("Unexpected response source")
                    return data.split(b"\t")
                deadline = time.monotonic() + 8
                while True:
                    fields = query(b"MTB1\tLIST\t" + nonce, (ip,master_port))
                    if fields[:3] != [b"MTB1", b"LIST", nonce]:
                        raise RuntimeError("Invalid registry response")
                    if b"127.0.0.1:25565" in fields[3:]:
                        break
                    if time.monotonic() >= deadline:
                        raise RuntimeError("Game server did not register")
                    time.sleep(.2)
                fields = query(b"MTB1\tPING\t" + nonce, (ip,port+1))
                if (fields[:8] != [b"MTB1",b"PONG",nonce,b"25565",b"0",b"4",b"52",b"1.0.0-rc2.10"]
                        or len(fields) != 12 or fields[9] != identity.encode() or fields[10] != b"0"):
                    raise RuntimeError(f"Unexpected discovery metadata: {fields}")
                for content, expected in [(identity,0), ("wrong-profile",7)]:
                    result = subprocess.run([str(package / "openmw-launcher.exe"), "--mt-browser-test",
                                             ip, str(port), str(master_port), content],
                                            cwd=package, timeout=12)
                    if result.returncode != expected:
                        raise RuntimeError(f"Qt browser compatibility check: {result.returncode}, expected {expected}")
                for index, file in enumerate((fixture,second)):
                    row = query(b"MTB1\tMODS\t" + nonce + b"\t" + str(index).encode(), (ip,port+1))
                    if (len(row) != 10 or row[:6] != [b"MTB1",b"MOD",nonce,b"2",str(index).encode(),b"52"]
                            or row[7:] != [b"1",file.name.encode(),str(zlib.crc32(file.read_bytes())).encode()]):
                        raise RuntimeError(f"Incorrect live content row: {row}")
                local = json.loads((profile/"manifest.json").read_text())
                candidates = [(local,0), (list(reversed(local)),13),
                              ([local[0]],13), ([[local[0][0],0],local[1]],13)]
                for index,(entries,expected) in enumerate(candidates):
                    manifest = work/f"compare-{index}.json"
                    manifest.write_text(json.dumps(entries),encoding="ascii")
                    result = subprocess.run([str(package/"openmw-launcher.exe"),"--mt-mod-manager-test",
                                             ip,str(port),str(manifest)],cwd=package,timeout=12)
                    if result.returncode != expected:
                        raise RuntimeError(f"Qt mod manager test {index}: {result.returncode}, expected {expected}")
                print("MT_MOD_MANAGER_LIVE_COMPARE_OK",flush=True)
                print("MT_BROWSER_NATIVE_REGISTRY_OK", flush=True)
                if server.wait(timeout=55) != 0:
                    raise RuntimeError("Discovery server shutdown failed")
                deadline = time.monotonic() + 15
                while True:
                    fields = query(b"MTB1\tLIST\t" + nonce, (ip,master_port))
                    if b"127.0.0.1:25565" not in fields[3:]:
                        break
                    if time.monotonic() >= deadline:
                        raise RuntimeError("Stale registration did not expire")
                    time.sleep(.5)
                print("MT_MASTER_EXPIRY_OK", flush=True)
        finally:
            for proc in (server,master):
                if proc is not None and proc.poll() is None:
                    proc.kill()
                    proc.wait()

if __name__ == "__main__":
    main()
