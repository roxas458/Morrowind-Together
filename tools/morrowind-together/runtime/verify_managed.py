"""Exercise the packaged Qt controller and the native world lock / stdin shutdown."""
import argparse
import hashlib
from pathlib import Path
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
    fixture = work / "MT-managed.esm"
    fixture.write_bytes(b"123456789")
    subprocess.run([sys.executable,str(package/"prepare_local.py"),str(fixture),
                    "--profile","managed-test"],cwd=package,check=True,timeout=30)
    profile = package/"managed-test"
    identity = "mt-"+hashlib.sha256((profile/"manifest.json").read_bytes().strip()).hexdigest()
    server = str(package/"tes3mp-server.exe")
    world = profile/"world.mtw"
    base = [server,"--config",str(profile/"server.cfg"),"--world-save",str(world),
            "--world-save-id",identity,"--headless","--no-logs","--mt-managed"]
    subprocess.run([str(package/"openmw-launcher.exe"),"--mt-managed-test",str(profile),
                    identity,"25565"],cwd=package,check=True,timeout=50)
    subprocess.run([server,"--check-world-save",str(world),identity],cwd=package,check=True,timeout=10)
    print("MT_MANAGED_QT_RESTART_OK",flush=True)
    log = work/"server.log"
    with log.open("wb") as stream:
        process = subprocess.Popen(base,cwd=package,stdin=subprocess.PIPE,stdout=stream,
                                   stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic()+15
            while "MT_MANAGED_READY" not in log.read_text(encoding="utf-8",errors="replace"):
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("Managed server did not start")
                time.sleep(.1)
            before = world.read_bytes()
            # Same world, different config port: only the world lock should reject it.
            second_config = profile/"duplicate.cfg"
            second_config.write_text((profile/"server.cfg").read_text().replace("port = 25565","port = 25575",1))
            duplicate = base.copy()
            duplicate[2] = str(second_config)
            result = subprocess.run(duplicate,cwd=package,input=b"",stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT,timeout=10)
            (work/"duplicate.log").write_bytes(result.stdout)
            if result.returncode == 0 or b"Cannot acquire exclusive world lock" not in result.stdout:
                raise RuntimeError("Duplicate world was not rejected by native lock")
            if world.read_bytes() != before:
                raise RuntimeError("Rejected process modified world")
            print("MT_MANAGED_WORLD_LOCK_OK",flush=True)
            # EOF simulates closing the launcher control channel.
            process.stdin.close()
            if process.wait(timeout=15) != 0:
                raise RuntimeError("Managed EOF shutdown failed")
            evidence = log.read_text(encoding="utf-8",errors="replace")
            if "MT_MANAGED_STOP_REQUESTED" not in evidence or "MT_MANAGED_SAVE_OK" not in evidence:
                raise RuntimeError("Missing managed shutdown markers")
            subprocess.run([server,"--check-world-save",str(world),identity],cwd=package,check=True,timeout=10)
            print("MT_MANAGED_EOF_SAVE_OK",flush=True)
        finally:
            if process.poll() is None:
                if not process.stdin.closed:
                    process.stdin.close()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()

if __name__ == "__main__":
    main()
