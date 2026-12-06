#!/usr/bin/env bash
# Host a co-op game: the game starts hosting; then New Game or Load Game.
#   ./host.sh          Host Co-op: two players, two characters each
#   ./host.sh paired   the same
# Host Three-Player is retired (issue #245); "./host.sh story" hosts Host Co-op.
set -u
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/scripts/common.sh"
COOP_MODE=${1:-paired}
case "$COOP_MODE" in
    paired|story) COOP_MODE=paired; layout="Host Co-op" ;;
    *) say "Unknown mode '$COOP_MODE'. Use paired."; exit 2 ;;
esac
export COOP_MODE
ensure_setup
say "Starting the game as host ($layout). Open Co-op to copy an invite or a configured service code."
start_engine --host --coop-record "$(record_path host)"
