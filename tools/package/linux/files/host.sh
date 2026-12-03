#!/usr/bin/env bash
# Host a co-op game: the game starts hosting; then New Game or Load Game.
set -u
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/scripts/common.sh"
ensure_setup
say "Starting the game as host. Open Co-op to copy an invite or a configured service code."
start_engine --host --coop-record "$(record_path host)"
