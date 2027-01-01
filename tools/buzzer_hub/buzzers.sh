#!/usr/bin/env bash
# Choose what Brian's game listens to. Run on the game server (VPS).
#   ./buzzers.sh status | wired | buzzair | both
#   ./buzzers.sh practice    both, with a pretend BuzzAir (no hardware)
#   ./buzzers.sh check [n]   in practice: test it; n = also wait for n wired buttons
#   ./buzzers.sh press <n>   in practice: press pretend BuzzAir controller n
# The Pi's address comes from WIRED_URL, or is remembered in
# ~/buzzer-wired-url after the first run. Restarts only the game server;
# the scores are on disk, but do it between games.
set -euo pipefail
export PATH="$HOME/.npm-global/bin:$PATH"
# pm2 stores the environment of whoever calls it with each process. Give it a
# bare one, so no key or setting from this shell reaches the game or the hub.
# The game keeps the settings it already has; only JUDGE_URL changes, and
# WIRED_JUDGE_URL, which the source switch on /gameadmin needs to find the Pi.
bare() { env -i HOME="$HOME" PATH="$PATH" ${PM2_HOME:+PM2_HOME="$PM2_HOME"} "$@"; }
APP=game-show-server
WAIT=${WAIT:-5}  # seconds for a restart to settle
GAME=http://127.0.0.1:3001
SAVED="$HOME/buzzer-wired-url"
here=$(cd "$(dirname "$0")" && pwd)

if [ -n "${WIRED_URL:-}" ]; then echo "$WIRED_URL" > "$SAVED"; fi
wired() { cat "$SAVED" 2>/dev/null || { echo "First set the Pi's address: WIRED_URL=http://<pi>:3001 $0 $1" >&2; exit 1; }; }
answers() { curl -s -m 4 "$1/api/buzzer/state" || true; }
use() {
  local pi; pi=$(cat "$SAVED" 2>/dev/null || true)
  bare JUDGE_URL="$1" ${pi:+"WIRED_JUDGE_URL=$pi"} pm2 restart "$APP" --update-env > /dev/null
  sleep "$WAIT"
  echo "Game now uses $1"
  echo "Answer: $(answers "$GAME")"
  echo "Good if it shows windowState."
}

PRETEND=http://127.0.0.1:3012
hub() {  # hub <the Pi> <BuzzAir>
  no_hub
  bare SOURCES="wired=$1,buzzair=$2" pm2 start "$here/hub.mjs" --name buzzer-hub > /dev/null
  sleep "$WAIT"
  echo "Connected: $(curl -s -m 4 http://127.0.0.1:3004/api/buzzer/sources || echo 'hub not answering')"
  use http://127.0.0.1:3004
}
no_practice() { pm2 delete buzzer-practice > /dev/null 2>&1 || true; }
# A hub left running resets the Pi or Bridge each time it reconnects.
no_hub() { pm2 delete buzzer-hub > /dev/null 2>&1 || true; }

case "${1:-status}" in
  wired)
    url=$(wired wired)  # on its own line: no address, no restart
    use "$url"
    no_hub; no_practice ;;
  buzzair)
    use http://127.0.0.1:3002
    no_hub; no_practice ;;
  both)
    url=$(wired both)
    no_practice
    hub "$url" http://127.0.0.1:3002 ;;
  practice)
    url=$(wired practice)
    no_practice
    bare pm2 start "$here/pretend.mjs" --name buzzer-practice > /dev/null
    hub "$url" "$PRETEND"
    echo "PRACTICE: BuzzAir is pretend. Don't pm2 save. When done: $0 wired" ;;
  check)
    url=$(wired check)
    WIRED="$url" BUZZAIR="$PRETEND" GAME="$GAME" exec node "$here/check.mjs" "${2:-0}" ;;
  press)
    curl -s -m 4 -X POST "$PRETEND/api/buzzer/simulate/${2:?which controller number?}" || { echo "not in practice" >&2; exit 1; }
    echo ;;
  status)
    echo "game uses   $(pm2 env "$(pm2 id "$APP" | tr -dc 0-9)" | sed -n 's/^JUDGE_URL: *//p' | sed 's/\x1b\[[0-9;]*m//g')"
    echo "/gameadmin  $(curl -s -m 4 "$GAME/api/buzzer-source" | sed -n 's/^{"source":"\([a-z]*\)".*/\1/p')"
    echo "game        $(answers "$GAME")"
    url=$(wired status) || url=
    echo "wired (Pi)  ${url:+$(answers "$url")}"
    echo "BuzzAir     $(answers http://127.0.0.1:3002)"
    echo "hub         $(curl -s -m 4 http://127.0.0.1:3004/api/buzzer/sources || echo off)"
    curl -s -m 2 "$PRETEND/api/buzzer/state" > /dev/null && echo "PRACTICE is on: BuzzAir is pretend" || true ;;
  *) sed -n '2,10p' "$0"; exit 1 ;;
esac
