#!/usr/bin/env bash
# One entry point: finds your games the first time, then Host / Join / Play solo.
#   ./play.sh            a small menu
#   ./play.sh host       host a three-player game (host plus two companions)
#   ./play.sh host paired  host a two-player game (two characters each)
#   ./play.sh join CODE  join with a code or ip:port
#   ./play.sh solo       play without co-op
#   ./play.sh setup      choose the game folders again
#   ./play.sh report     pack logs and settings for a bug report
# On a Steam Deck, add this file as a non-Steam game in Desktop Mode; with no
# terminal the questions appear as dialogs.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
. "$ROOT/scripts/common.sh"

mode=${1:-}
if [ -z "$mode" ]; then
    ensure_setup
    name=$(cfg_get "$CONFIG" coop-name)
    say "KotOR: Bonds of the Force — playing as ${name:-Player}"
    say "  1) Host Co-op (two players, two characters each)"
    say "  2) Host Three-Player (host plus up to two companions)"
    say "  3) Join a co-op game"
    say "  4) Play solo"
    say "  5) Change game folders / name"
    say "  6) Report a bug"
    choice=$(ask "Choose 1-6:" "")
    case "$choice" in
        1) set -- host paired; mode=host ;;
        2) set -- host story; mode=host ;;
        3) mode=join ;;
        4) mode=solo ;;
        5) mode=setup ;;
        6) mode=report ;;
        *) say "Nothing chosen."; exit 0 ;;
    esac
fi
case "$mode" in
    host) shift; exec "$ROOT/host.sh" "$@" ;;
    join) shift; exec "$ROOT/join.sh" "$@" ;;
    solo) ensure_setup; start_engine --coop-record "$(record_path solo)" ;;
    setup) exec "$ROOT/setup.sh" ;;
    report) exec "$ROOT/report-bug.sh" ;;
    *) say "Unknown option '$mode'. Use host [paired], join CODE, solo, setup or report."; exit 2 ;;
esac
