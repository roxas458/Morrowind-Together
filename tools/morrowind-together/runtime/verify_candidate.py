"""Exercise the actual generated server profile using the extracted candidate."""
import argparse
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
    fixture = work / "MT-candidate.esm"
    fixture.write_bytes(b"123456789")
    second = work / "MT-second.esp"
    second.write_bytes(b"second fixture")
    def python(script, *argv, expected=0):
        result = subprocess.run([sys.executable, str(package / "tools" / script), *map(str, argv)], cwd=package, timeout=30)
        if result.returncode != expected:
            raise RuntimeError(f"{script}: expected {expected}, got {result.returncode}")
    python("prepare_local.py", fixture, second, "--profile", "rc-order-test")
    manifest = package / "rc-order-test/manifest.json"
    python("verify_profile.py", manifest, fixture, second)
    python("verify_profile.py", manifest, second, fixture, expected=2)
    python("verify_profile.py", manifest, fixture, expected=1)
    second.write_bytes(b"different fixture")
    python("verify_profile.py", manifest, fixture, second, expected=2)
    second.unlink()
    python("verify_profile.py", manifest, fixture, second, expected=1)
    print("MT_RC_CONTENT_CHECK_OK", flush=True)

    python("prepare_local.py", fixture, "--profile", "rc-server-test")
    profile = package / "rc-server-test"
    # Add a bounded clean-shutdown timer to the generated test copy only.
    script = profile / "server/scripts/local.lua"
    with script.open("a", encoding="ascii") as stream:
        stream.write("\nlocal ready = OnServerPostInit\n"
                     "function OnServerPostInit()\n"
                     "    ready()\n"
                     "    tes3mp.StartTimer(tes3mp.CreateTimer(\"CandidateStop\", 20000))\n"
                     "end\n"
                     "function CandidateStop() tes3mp.StopServer(0) end\n")
    log = work / "server.log"
    with log.open("wb") as stream:
        server = subprocess.Popen([str(package / "tes3mp-server.exe"), "--headless", "--no-logs",
                                   "--config", str(profile / "server.cfg")],
                                  cwd=package, stdout=stream, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 15
            while "Server initialization finished; entering network loop" not in log.read_text(encoding="utf-8", errors="replace"):
                if server.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("Generated candidate server failed to start")
                time.sleep(0.1)
            client = str(package / "tes3mp.exe")
            with (work / "client.log").open("wb") as out:
                good = subprocess.run([client, "--mt-file-check", "25565", str(fixture), "CandidatePeer"],
                                      cwd=package, stdout=out, stderr=subprocess.STDOUT, timeout=12)
                if good.returncode != 0:
                    raise RuntimeError(f"Matching generated profile rejected: {good.returncode}")
                bad = subprocess.run([client, "--mt-connect-check", "25565", fixture.name, "54321", "WrongContent"],
                                     cwd=package, stdout=out, stderr=subprocess.STDOUT, timeout=12)
                if bad.returncode != 6:
                    raise RuntimeError(f"Wrong checksum not rejected: {bad.returncode}")
            if server.wait(timeout=30) != 0:
                raise RuntimeError("Generated server shutdown failed")
            evidence = log.read_text(encoding="utf-8", errors="replace")
            if evidence.count("MT_SERVER_HANDSHAKE_OK") != 1 or "incompatible data files" not in evidence:
                raise RuntimeError("Missing server-side handshake or checksum rejection")
            if "MT_LOCAL_SERVER_READY" not in evidence:
                raise RuntimeError("Missing generated profile startup marker")
            print("MT_RC_GENERATED_SERVER_OK", flush=True)
        finally:
            if server.poll() is None:
                server.kill()
                server.wait()

if __name__ == "__main__":
    main()
