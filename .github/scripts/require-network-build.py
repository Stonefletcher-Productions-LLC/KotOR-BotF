"""Fail CI if the shipping GNS translation unit was configured as a stub."""
import json
import sys
from pathlib import Path

commands = json.loads(Path(sys.argv[1]).read_text())
transport = [entry for entry in commands if Path(entry["file"]).name == "gnstransport.cpp"]
if not transport:
    raise SystemExit("No shipping gnstransport.cpp compilation found")
for entry in transport:
    command = entry.get("command", " ".join(entry.get("arguments", [])))
    if "-DREONE_HAVE_GNS=1" not in command and "/DREONE_HAVE_GNS=1" not in command:
        raise SystemExit("Shipping co-op transport configured without REONE_HAVE_GNS=1")
print("Verified shipping GameNetworkingSockets transport is enabled")
