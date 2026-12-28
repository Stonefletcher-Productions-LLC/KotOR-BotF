"""Check one paired Game6 rescue replay from two --coop-record files.

Use fresh logs for one run. Inspect captures separately for framing/occlusion.
No game data or player names are needed by this check.
"""

import argparse
import json
from pathlib import Path


def check(path, role):
    run = []
    crossed = False
    fought = False
    gate_started = False
    initial_hp = None
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            sample = json.loads(line)
            net = sample.get("coop", {})
            gate = net.get("undercityGate")
            if not gate or net.get("role") != role:
                continue
            actor = gate.get("outcastman046", {})
            if gate.get("entry") == 2 and actor.get("visible") and actor.get("nodeEnabled"):
                run.append(actor["position"][1])
            enemy = gate.get("hendarsfate", {})
            if gate.get("entry") == 17:
                gate_started = True
                initial_hp = enemy.get("hp")
            if gate_started and "entry" not in gate:
                # Both the story roster and the guest's local party must get
                # outside before the gate shuts. A client mirrors HP, but its
                # AI is suppressed so it may never set its own combat flag.
                party = sample["party"]
                crossed |= bool(party) and all(member["pos"][1] > 203 for member in party)
                if initial_hp and enemy:
                    fought |= enemy["hp"] < initial_hp
    errors = []
    if len(run) < 2 or run[0] - min(run) < 5:
        errors.append("no visible Hendar run sampled during entry 2")
    if not gate_started:
        errors.append("gate opening was not sampled")
    if not crossed:
        errors.append("party did not cross the gate")
    if not fought:
        errors.append("no post-dialogue Rakghoul combat sampled")
    print(role, "Hendar Y", [round(y, 1) for y in run], *errors)
    return not errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("guest", type=Path)
    args = parser.parse_args()
    host_ok = check(args.host, "host")
    guest_ok = check(args.guest, "client")
    raise SystemExit(0 if host_ok and guest_ok else 1)
