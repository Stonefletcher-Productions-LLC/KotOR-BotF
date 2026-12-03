#!/usr/bin/env bash
# Host a co-op game: the game starts hosting; then New Game or Load Game.
set -u
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/scripts/common.sh"
ensure_setup
say "Starting the game as host. Your join code shows in the Co-op screen and in game under Options > Co-op."
start_engine --host --coop-record "$(record_path host)"
