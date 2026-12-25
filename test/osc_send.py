#!/usr/bin/env python3
"""Minimal pure-Python OSC sender for testing the OSC-for-OBS plugin.

Usage:
    python osc_send.py /scene 1
    python osc_send.py /scene Wide
    python osc_send.py /Webcam_1/Text_1/visible 1
    python osc_send.py --host 192.168.1.50 --port 3333 /go

Arguments are typed automatically: integers -> OSC int, decimals -> OSC
float, everything else -> OSC string. Quote arguments containing spaces:

    python osc_send.py "/scene" "Webcam 1"
"""
import socket
import struct
import sys


def osc_string(s: str) -> bytes:
    b = s.encode("utf-8") + b"\x00"
    pad = (4 - len(b) % 4) % 4
    return b + b"\x00" * pad


def build_message(address: str, args: list) -> bytes:
    tags = ","
    bodies = b""
    for a in args:
        if isinstance(a, bool):
            tags += "T" if a else "F"
        elif isinstance(a, int):
            tags += "i"
            bodies += struct.pack(">i", a)
        elif isinstance(a, float):
            tags += "f"
            bodies += struct.pack(">f", a)
        else:
            tags += "s"
            bodies += osc_string(str(a))
    return osc_string(address) + osc_string(tags) + bodies


def parse_arg(s: str):
    try:
        return int(s)
    except ValueError:
        pass
    try:
        return float(s)
    except ValueError:
        pass
    return s


def main(argv: list) -> int:
    host = "127.0.0.1"
    port = 3333
    rest = []

    i = 0
    while i < len(argv) and argv[i].startswith("--"):
        if argv[i] == "--host" and i + 1 < len(argv):
            host = argv[i + 1]
            i += 2
        elif argv[i] == "--port" and i + 1 < len(argv):
            port = int(argv[i + 1])
            i += 2
        else:
            print(f"unknown option: {argv[i]}", file=sys.stderr)
            return 1

    rest = argv[i:]
    if not rest:
        print(__doc__)
        return 1

    address = rest[0]
    if not address.startswith("/"):
        print(f"address must start with '/': {address}", file=sys.stderr)
        return 1
    args = [parse_arg(a) for a in rest[1:]]

    packet = build_message(address, args)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.sendto(packet, (host, port))

    pretty = " ".join(str(a) for a in args)
    print(f"sent to {host}:{port}: {address} {pretty}".rstrip())
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))