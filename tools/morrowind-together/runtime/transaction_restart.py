"""Kill only this test's server after a commit, then recover the pending guest."""
import argparse
from contextlib import ExitStack
from pathlib import Path
import subprocess
import tempfile
import time


def wait_for(process, log, marker):
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if marker in log.read_text(errors="replace"):
            return
        if process.poll() is not None:
            break
        time.sleep(0.1)
    raise RuntimeError(f"Missing {marker}, exit={process.poll()}")


def binary(build, name):
    choices = [p for p in build.rglob("*") if p.is_file() and p.name in (name, name + ".exe")]
    if len(choices) != 1:
        raise RuntimeError(f"Expected one {name} in {build}, got {choices}")
    return choices[0].resolve()


def exercise(build, work):
    server = binary(build, "tes3mp-server")
    client = binary(build, "mt-client-check")
    source = Path(__file__).resolve().parent
    scripts = work / "runtime-server" / "scripts"
    scripts.mkdir(parents=True)
    (scripts.parent / "data").mkdir()
    (scripts / "runtime.lua").write_bytes((source / "runtime.lua").read_bytes())
    args = [server, "--no-logs", "--headless", "--config", source / "runtime.cfg",
            "--world-save", work / "restart.mtw", "--world-save-id", "mt-receipt-restart"]
    with ExitStack() as stack:
        def spawn(name, argv):
            log = work / (name + ".log")
            stream = stack.enter_context(log.open("wb"))
            proc = subprocess.Popen(argv, cwd=work, stdin=subprocess.PIPE, stdout=stream, stderr=subprocess.STDOUT)
            def stop():
                if proc.poll() is None:
                    proc.kill()
                proc.wait(timeout=10)
                proc.stdin.close()
            stack.callback(stop)
            return proc, log

        ready = "Server initialization finished; entering network loop"
        first, server_log = spawn("original", args)
        wait_for(first, server_log, ready)
        peer, peer_log = spawn("peer", [client, "--mt-container-restart-probe"])
        wait_for(peer, peer_log, "MT_READY_FOR_SERVER_RESTART")
        if server_log.read_text(errors="replace").count("MT_CONTAINER_TRANSFER_COMMITTED") != 4:
            raise RuntimeError("The original server did not commit exactly four transfers")
        first.kill()
        first.wait(timeout=10)
        second, restored_log = spawn("restored", args)
        wait_for(second, restored_log, ready)
        peer.stdin.write(b"resume\n")
        peer.stdin.flush()
        if peer.wait(timeout=20) or "MT_RECEIPT_AFTER_RESTART_OK" not in peer_log.read_text(errors="replace"):
            raise RuntimeError(f"Pending receipt recovery failed, exit={peer.returncode}")
        text = restored_log.read_text(errors="replace")
        if "MT_TRANSFER_RECEIPTS_RESTORED count=2" not in text or "MT_CONTAINER_TRANSFER_COMMITTED" in text:
            raise RuntimeError("The restarted server lost receipts or repeated a transaction")
        print("MT_RECEIPT_AFTER_RESTART_OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", required=True, type=Path)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="mt-receipts-") as directory:
        root = Path(directory)
        try:
            exercise(options.build, root)
        except Exception:
            for path in root.glob("*.log"):
                print(path.name, path.read_text(errors="replace")[-2000:])
            raise
