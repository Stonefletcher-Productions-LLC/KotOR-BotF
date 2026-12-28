"""Verify a fresh paired turret replay using the guest log and a host mgstate trace.

Write the JSON output of mgstate once per sample to a JSONL file. Sample after
module entry, during guest fire and until the host leaves the turret module.
Do not set fighter globals manually. Use a separate guest log for each run.
"""

import argparse
import json
from pathlib import Path


def check(trace, guest):
    seen = set()
    guest_fire = False
    exited = False
    for line in trace.read_text(encoding="utf-8").splitlines():
        state = json.loads(line)
        if not state.get("active"):
            exited |= bool(seen)
            continue
        if state["module"].lower() != "m12ab" or state["elapsed"] < 0.2:
            continue
        alive = state["enemiesAlive"]
        count = state["globals"]["ebo_num_fighters"]
        if count != alive:
            raise ValueError(f"Mission counter {count} disagrees with {alive} surviving fighters")
        seen.add(alive)
        coop = state["coop"]
        guest_fire |= coop["remote"] and coop["controls"] > 0 and state["turret"]["hits"] > 0

    log = guest.read_text(encoding="utf-8", errors="replace")
    if 6 not in seen or not any(0 < n < 6 for n in seen) or not guest_fire:
        raise ValueError("Missing initial fighters or guest-controlled combat")
    if not exited or "Your turret run is over: 6 of 6 destroyed" not in log:
        raise ValueError("No confirmed six-fighter finish and exit")
    print("Guest turret verified. Fighter counts sampled", sorted(seen, reverse=True))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("guest", type=Path)
    args = parser.parse_args()
    check(args.trace, args.guest)
