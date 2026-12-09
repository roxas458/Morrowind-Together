"""Exercise the packaged Qt controller and the native world lock / stdin shutdown."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import time
import uuid

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    args = parser.parse_args()
    package, work = args.package.resolve(), args.work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    fixture = work / "MT-managed.esm"
    fixture.write_bytes(b"123456789")
    subprocess.run([sys.executable,str(package/"tools"/"prepare_local.py"),str(fixture),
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
            result = subprocess.run([server,"--mt-world-backup",str(world),identity,uuid.uuid4().hex],
                                    cwd=package,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=10)
            if result.returncode == 0 or b"Cannot acquire exclusive world lock" not in result.stdout:
                raise RuntimeError("Backup operation failed to honor active world lock")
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

    def op(*args, expected=0):
        result = subprocess.run([server,*args],cwd=package,stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT,timeout=15)
        if (result.returncode == 0) != (expected == 0):
            raise RuntimeError(f"Unexpected snapshot result: {result.stdout!r}")
        return result.stdout

    snapshot_id = uuid.uuid4().hex
    original = world.read_bytes()
    op("--mt-world-backup",str(world),identity,snapshot_id)
    snapshot = profile/"backups"/snapshot_id/"snapshot.mtw"
    op("--check-world-save",str(snapshot),identity)
    op("--mt-world-backup",str(world),identity,snapshot_id,expected=1)
    if world.read_bytes() != original:
        raise RuntimeError("Backup changed original world")
    broken_id = uuid.uuid4().hex
    broken_dir = profile/"backups"/broken_id
    broken_dir.mkdir()
    (broken_dir/"snapshot.mtw").write_bytes(b"corrupt")
    op("--mt-world-restore",str(world),identity,broken_id,uuid.uuid4().hex,expected=1)
    op("--mt-world-restore",str(world),"another-world",snapshot_id,uuid.uuid4().hex,expected=1)
    if world.read_bytes() != original:
        raise RuntimeError("Rejected restore changed original world")
    # Simulate damaged primary. Restore should archive it and recover verified data.
    world.write_bytes(b"damaged primary")
    safety = uuid.uuid4().hex
    op("--mt-world-restore",str(world),identity,snapshot_id,safety)
    if (profile/"backups"/safety/"world.mtw").read_bytes() != b"damaged primary":
        raise RuntimeError("Restore failed to archive damaged generation")
    if world.read_bytes() != snapshot.read_bytes():
        raise RuntimeError("Restore did not install exact validated snapshot")
    op("--check-world-save",str(world),identity)
    print("MT_WORLD_SNAPSHOT_BACKUP_RESTORE_OK",flush=True)

    # A named world separates its save ID from the content discovery ID.
    named = profile/"named-fixture"
    named.mkdir()
    named_world = named/"world.mtw"
    named_id = "mtw-"+uuid.uuid4().hex+"-"+identity[3:]
    named_args = base.copy()
    named_args[named_args.index("--world-save")+1] = str(named_world)
    named_args[named_args.index("--world-save-id")+1] = named_id
    named_args += ["--mt-bind-address","127.0.0.1","--mt-bind-port","25575",
                   "--mt-content-id",identity,"--mt-discovery"]
    named_log = work/"named.log"
    with named_log.open("wb") as stream:
        process = subprocess.Popen(named_args,cwd=package,stdin=subprocess.PIPE,stdout=stream,stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic()+15
            while "MT_MANAGED_READY" not in named_log.read_text(encoding="utf-8",errors="replace"):
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("Named world startup failed")
                time.sleep(.1)
            import socket
            nonce=b"0123456789abcdef"
            with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
                sock.settimeout(2)
                sock.sendto(b"MTB1\tPING\t"+nonce,("127.0.0.1",25576))
                reply,src=sock.recvfrom(2048)
                fields=reply.split(b"\t")
                if src != ("127.0.0.1",25576) or fields[:4]!=[b"MTB1",b"PONG",nonce,b"25575"] or fields[9]!=identity.encode():
                    raise RuntimeError("Named world did not preserve browser content identity")
            process.stdin.close()
            if process.wait(timeout=15)!=0: raise RuntimeError("Named world shutdown failed")
            op("--check-world-save",str(named_world),named_id)
            op("--check-world-save",str(named_world),identity,expected=1)
            print("MT_NAMED_WORLD_IDENTITY_OK",flush=True)
        finally:
            if process.poll() is None:
                if not process.stdin.closed: process.stdin.close()
                try: process.wait(timeout=5)
                except subprocess.TimeoutExpired: process.kill(); process.wait()

if __name__ == "__main__":
    main()
