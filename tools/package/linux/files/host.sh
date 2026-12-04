#!/usr/bin/env bash
# Host a co-op game: the game starts hosting; then New Game or Load Game.
#   ./host.sh          Host Three-Player: up to three players, one character each
#   ./host.sh paired   Host Co-op: two players, two characters each
set -u
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/scripts/common.sh"
COOP_MODE=${1:-story}
case "$COOP_MODE" in
    paired) layout="Host Co-op" ;;
    story) layout="Host Three-Player" ;;
    *) say "Unknown mode '$COOP_MODE'. Use paired or story."; exit 2 ;;
esac
export COOP_MODE
ensure_setup
say "Starting the game as host ($layout). Open Co-op to copy an invite or a configured service code."
start_engine --host --coop-record "$(record_path host)"
