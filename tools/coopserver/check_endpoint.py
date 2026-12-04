#!/usr/bin/env python3
"""Check join-code signalling and advertised STUN from a player network."""

import argparse
import base64
import json
import secrets
import socket
import sys

from turnrelay import BINDING, SUCCESS, build, parse


def exchange(stream, expected, **request):
    if request:
        stream.write(json.dumps(request).encode() + b"\n")
        stream.flush()
    response = json.loads(stream.readline(16385))
    if not isinstance(response, dict):
        raise RuntimeError(f"Expected {expected}, got a reply that is not a JSON object")
    if response.get("op") != expected:
        raise RuntimeError(f"Expected {expected}, got {response.get('op')}: {response.get('error', '')}")
    return response


def check_stun(endpoint, timeout):
    host, port = endpoint.rsplit(":", 1)
    tid = secrets.token_bytes(12)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.settimeout(timeout)
        sock.connect((host, int(port)))
        sock.send(build(BINDING, tid, []))
        reply = parse(sock.recv(4096))
    if not reply or reply.type != (BINDING | SUCCESS) or reply.tid != tid:
        raise RuntimeError("STUN returned an invalid binding response")


def check(host, port, timeout):
    host_id = "kc-" + secrets.token_hex(8)
    guest_id = "kc-" + secrets.token_hex(8)
    with socket.create_connection((host, port), timeout) as host_sock:
        with host_sock.makefile("rwb") as host_stream:
            hosted = exchange(host_stream, "hosted", op="host", v=1, id=host_id, max=1)
            stun = hosted["ice"]["stun"]
            if not stun or not hosted["ice"]["turn"]:
                raise RuntimeError("The service did not advertise both STUN and TURN")
            with socket.create_connection((host, port), timeout) as guest_sock:
                with guest_sock.makefile("rwb") as guest_stream:
                    joined = exchange(guest_stream, "joined", op="join", v=1, id=guest_id, code=hosted["code"])
                    peer = exchange(host_stream, "peer")
                    if joined["host"] != host_id or peer["id"] != guest_id or joined["peer"] != peer["peer"]:
                        raise RuntimeError("The code resolved to an unexpected session")
                    payload = base64.b64encode(secrets.token_bytes(16)).decode()
                    host_stream.write(json.dumps({"op": "signal", "peer": peer["peer"], "data": payload}).encode() + b"\n")
                    host_stream.flush()
                    if exchange(guest_stream, "signal")["data"] != payload:
                        raise RuntimeError("The forwarded signalling payload did not match")
    print("PASS: host registered, guest resolved the code, and signalling was forwarded")
    for endpoint in stun:
        check_stun(endpoint, timeout)
        print(f"PASS: UDP STUN binding at {endpoint}")
    print("TURN was advertised. Verify actual relay traffic with a forced-relay game join.")


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("host", help="join-code service hostname or address")
    args.add_argument("--port", type=int, default=27200)
    args.add_argument("--timeout", type=float, default=5)
    options = args.parse_args()
    try:
        check(options.host, options.port, options.timeout)
    except (OSError, ValueError, KeyError, TypeError, RuntimeError) as exc:
        print(f"Endpoint check failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
