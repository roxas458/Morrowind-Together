"""Opt-in, private Morrowind Together UDP registry. No gameplay relay or NAT traversal."""
import argparse
import ipaddress
import re
import socket
import time

TTL = 12.0
LIMIT = 48
NONCE = re.compile(rb"[0-9a-f]{16}")

class Registry:
    def __init__(self):
        self.entries = {}

    def handle(self, data, source, now):
        for endpoint, expiry in list(self.entries.items()):
            if expiry <= now:
                del self.entries[endpoint]
        if len(data) > 128:
            return None
        fields = data.split(b"\t")
        if len(fields) != 3 or fields[0] != b"MTB1":
            return None
        if fields[1] == b"REGISTER":
            if not fields[2].isdigit() or len(fields[2]) > 5:
                return None
            port = int(fields[2])
            # Use observed source IP and require discovery socket = game port + 1.
            if not 1 <= port < 65535 or source[1] != port + 1:
                return None
            endpoint = (source[0], port)
            if endpoint in self.entries or len(self.entries) < LIMIT:
                self.entries[endpoint] = now + TTL
            return None
        if fields[1] == b"LIST" and NONCE.fullmatch(fields[2]):
            endpoints = [f"{ip}:{port}".encode("ascii") for ip, port in sorted(self.entries)]
            return b"\t".join([b"MTB1", b"LIST", fields[2], *endpoints])
        return None

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=25561)
    args = parser.parse_args()
    address = ipaddress.IPv4Address(args.bind)
    if address.is_unspecified or address.is_multicast or not 1 <= args.port <= 65535:
        parser.error("Use a specific trusted LAN/VPN IPv4 and valid port")
    registry = Registry()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind((str(address), args.port))
        print(f"MT_MASTER_READY {address}:{args.port}", flush=True)
        while True:
            data, source = sock.recvfrom(129)
            response = registry.handle(data, source, time.monotonic())
            if response is not None:
                sock.sendto(response, source)

if __name__ == "__main__":
    main()
