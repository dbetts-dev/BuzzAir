#!/usr/bin/env bash
# Choose what Brian's game listens to. Run on the game server (VPS).
#   ./buzzers.sh status | wired | buzzair | both
# The Pi's address comes from WIRED_URL, or is remembered in
# ~/buzzer-wired-url after the first run. Restarts only the game server;
# the scores are on disk, but do it between games.
set -euo pipefail
export PATH="$HOME/.npm-global/bin:$PATH"
# --update-env hands this shell's settings to the game: keep strays out.
unset PORT BIND_ADDR HARDWARE_INPUT GAME_URL HUB_HOST HUB_PORT SOURCES
APP=game-show-server
WAIT=${WAIT:-5}  # seconds for a restart to settle
GAME=http://127.0.0.1:3001
SAVED="$HOME/buzzer-wired-url"
here=$(cd "$(dirname "$0")" && pwd)

if [ -n "${WIRED_URL:-}" ]; then echo "$WIRED_URL" > "$SAVED"; fi
wired() { cat "$SAVED" 2>/dev/null || { echo "First set the Pi's address: WIRED_URL=http://<pi>:3001 $0 $1" >&2; exit 1; }; }
answers() { curl -s -m 4 "$1/api/buzzer/state" || true; }
use() {
  JUDGE_URL="$1" pm2 restart "$APP" --update-env > /dev/null
  sleep "$WAIT"
  echo "Game now uses $1"
  echo "Answer: $(answers "$GAME")"
  echo "Good if it shows windowState. If so, keep it over a reboot with: pm2 save"
}

case "${1:-status}" in
  wired)
    url=$(wired wired)  # on its own line: no address, no restart
    use "$url" ;;
  buzzair) use http://127.0.0.1:3002 ;;
  both)
    url=$(wired both)
    pm2 delete buzzer-hub > /dev/null 2>&1 || true
    SOURCES="wired=$url,buzzair=http://127.0.0.1:3002" \
      pm2 start "$here/hub.mjs" --name buzzer-hub > /dev/null
    sleep "$WAIT"
    echo "Connected: $(curl -s -m 4 http://127.0.0.1:3004/api/buzzer/sources || echo 'hub not answering')"
    use http://127.0.0.1:3004 ;;
  status)
    echo "game uses   $(pm2 env "$(pm2 id "$APP" | tr -dc 0-9)" | sed -n 's/^JUDGE_URL: *//p')"
    echo "game        $(answers "$GAME")"
    url=$(wired status) || url=
    echo "wired (Pi)  ${url:+$(answers "$url")}"
    echo "BuzzAir     $(answers http://127.0.0.1:3002)"
    echo "hub         $(curl -s -m 4 http://127.0.0.1:3004/api/buzzer/sources || echo off)" ;;
  *) sed -n '2,7p' "$0"; exit 1 ;;
esac
