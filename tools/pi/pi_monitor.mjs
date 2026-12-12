#!/usr/bin/env node
// Read-only monitor for Brian's game on the Pi. Changes nothing.
//
//   node pi_monitor.mjs [--url ws://127.0.0.1:3001/ws/buzzer]
//                       [--out ~/buzzair-monitor-<date>.jsonl]
//                       [--game ~/game-show] [--health-s 30]
//
// - Listens to the judge's buzzer socket (/ws/buzzer) and logs every event
//   (WINDOW_STATE, BUZZ_RECEIVED, BUZZ_ACCEPTED, BUZZ_EARLY, BUZZ_REJECTED,
//   RESET...) with a millisecond timestamp. It never sends anything: the
//   server only pushes a state snapshot on connect, so listening has no
//   effect on the game.
// - Prints one summary line per round: presses, winner, arm-to-win time.
// - Every --health-s seconds, and at once on a change: CPU temperature,
//   throttling (vcgencmd), load, and which USB serial devices are present
//   (so an unplug or re-enumeration shows up in the same log).
//
// Output: a human line per event on stdout, and one JSON object per line in
// --out. Stop with Ctrl+C. Needs Node 18+; uses Node's own WebSocket where
// there is one (Node 22+), otherwise the `ws` package from the game's
// server/node_modules (no install).

import { appendFileSync, existsSync, readdirSync, readFileSync, readlinkSync } from 'node:fs';
import { createRequire } from 'node:module';
import { execFile } from 'node:child_process';
import { homedir, loadavg } from 'node:os';
import { join } from 'node:path';

const args = Object.fromEntries(
  process.argv.slice(2).reduce((acc, a, i, all) => {
    if (a.startsWith('--')) acc.push([a.slice(2), all[i + 1]]);
    return acc;
  }, []),
);
const home = homedir();
const expand = (p) => (p && p.startsWith('~') ? join(home, p.slice(1)) : p);
const today = new Date().toISOString().slice(0, 10);
const URL_ = args.url ?? 'ws://127.0.0.1:3001/ws/buzzer';
const OUT = expand(args.out ?? `~/buzzair-monitor-${today}.jsonl`);
const GAME = expand(args.game ?? '~/game-show');
const HEALTH_S = Number(args['health-s'] ?? 30);

function loadWebSocket() {
  if (typeof globalThis.WebSocket === 'function') return globalThis.WebSocket;
  for (const dir of [join(GAME, 'server'), GAME]) {
    try {
      return createRequire(join(dir, 'package.json'))('ws');
    } catch { /* try the next place */ }
  }
  console.error(`No WebSocket: use Node 22+, or point --game at the game-show checkout (looked in ${GAME}).`);
  process.exit(1);
}
const WS = loadWebSocket();

const stamp = () => {
  const d = new Date();
  const pad = (n, w = 2) => String(n).padStart(w, '0');
  return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}.${pad(d.getMilliseconds(), 3)}`;
};

function record(kind, data, text) {
  const line = JSON.stringify({ t: new Date().toISOString(), kind, ...data });
  try {
    appendFileSync(OUT, line + '\n');
  } catch (err) {
    console.error(`Cannot write ${OUT}: ${err.message}`);
  }
  if (text) console.log(`${stamp()}  ${text}`);
}

// --- Rounds ---------------------------------------------------------------

let round = null; // { windowId, armedAt, presses, winner, elapsedMs }
let rounds = 0;

function endRound(why) {
  if (!round) return;
  rounds++;
  const r = round;
  round = null;
  record('round', { ...r, why },
    `ROUND ${r.windowId}: ${r.presses} press(es), winner ${r.winner ?? 'none'}` +
    (r.elapsedMs != null ? `, ${r.elapsedMs} ms after arm` : '') + ` (${why})`);
}

function onJudge(msg) {
  const p = msg.payload ?? {};
  const type = msg.type ?? '?';
  let text = type;
  switch (type) {
    case 'WINDOW_STATE': {
      text = `${p.windowState} ${p.windowId ?? ''}` +
        (p.isSteal ? ' steal' : '') + (p.earlyBuzzPenalty ? ' early-penalty' : '') +
        (Array.isArray(p.eligibleControllers) && p.eligibleControllers.length
          ? ` eligible [${p.eligibleControllers.join(',')}]` : '');
      if (p.windowState === 'WAITING' || p.windowState === 'ARMED') {
        if (round && round.windowId !== p.windowId) endRound('new window');
        if (!round) round = { windowId: p.windowId, armedAt: null, presses: 0, winner: null, elapsedMs: null };
        if (p.windowState === 'ARMED') round.armedAt = new Date().toISOString();
      } else if (p.windowState === 'IDLE') {
        endRound('idle');
      }
      break;
    }
    case 'BUZZ_RECEIVED':
      text = `  press ${p.controllerId}`;
      if (round) round.presses++;
      break;
    case 'BUZZ_ACCEPTED':
      text = `  WINNER ${p.controllerId} (${p.elapsedMs} ms after arm)`;
      if (round) { round.winner = p.controllerId; round.elapsedMs = p.elapsedMs; }
      break;
    case 'BUZZ_EARLY':
      text = `  early ${p.controllerId}, locked out`;
      break;
    case 'BUZZ_REJECTED':
      text = `  rejected ${p.controllerId} (${p.reason ?? '?'})`;
      break;
    case 'WINDOW_CLOSED':
      text = `closed ${p.windowId ?? ''}`;
      endRound('closed');
      break;
    case 'RESET':
      endRound('reset');
      break;
    case 'READY':
      text = '  ready';
      break;
    default:
      text = `${type} ${JSON.stringify(p)}`;
  }
  record('judge', { msg }, text);
}

// --- Socket ---------------------------------------------------------------

let connected = false;

function connect() {
  let ws;
  try {
    ws = new WS(URL_);
  } catch (err) {
    record('socket', { state: 'error', error: String(err.message ?? err) }, `socket error: ${err.message ?? err}`);
    setTimeout(connect, 2000);
    return;
  }
  const on = (ev, fn) => (ws.addEventListener ? ws.addEventListener(ev, fn) : ws.on(ev, fn));
  on('open', () => {
    connected = true;
    record('socket', { state: 'open', url: URL_ }, `connected to ${URL_}`);
  });
  on('message', (ev) => {
    const raw = ev?.data ?? ev; // browser-style event or ws Buffer
    const text = typeof raw === 'string' ? raw : raw.toString();
    try {
      onJudge(JSON.parse(text));
    } catch {
      record('raw', { text }, `unparsed: ${text.slice(0, 200)}`);
    }
  });
  on('close', () => {
    if (connected) record('socket', { state: 'closed' }, 'socket closed, retrying every 2 s');
    connected = false;
    setTimeout(connect, 2000);
  });
  on('error', () => { /* 'close' follows and retries */ });
}

// --- Pi health ------------------------------------------------------------

function serialDevices() {
  const out = [];
  try {
    for (const name of readdirSync('/dev/serial/by-id')) {
      let target = '';
      try { target = readlinkSync(join('/dev/serial/by-id', name)).split('/').pop(); } catch { /* gone */ }
      out.push(`${name} -> ${target}`);
    }
  } catch { /* no serial devices at all */ }
  return out.sort();
}

function throttled() {
  return new Promise((resolve) => {
    execFile('vcgencmd', ['get_throttled'], { timeout: 2000 }, (err, stdout) => {
      resolve(err ? null : stdout.trim().replace('throttled=', ''));
    });
  });
}

let lastKey = '';
let lastHealthAt = 0;

async function health() {
  let tempC = null;
  try {
    tempC = Number(readFileSync('/sys/class/thermal/thermal_zone0/temp', 'utf8')) / 1000;
  } catch { /* not a Pi */ }
  const h = {
    temp_c: tempC,
    throttled: await throttled(),
    load1: Number(loadavg()[0].toFixed(2)),
    serial: serialDevices(),
    acm0: existsSync('/dev/ttyACM0'),
    socket: connected,
    rounds,
  };
  const key = JSON.stringify([h.throttled, h.serial, h.socket]);
  const now = Date.now();
  if (key !== lastKey || now - lastHealthAt >= HEALTH_S * 1000) {
    const changed = lastKey && key !== lastKey;
    lastKey = key;
    lastHealthAt = now;
    record('health', h,
      `${changed ? 'CHANGED ' : ''}pi ${h.temp_c ?? '?'} C, throttled ${h.throttled ?? 'n/a'}, ` +
      `load ${h.load1}, serial [${h.serial.join('; ') || 'none'}], socket ${h.socket ? 'up' : 'down'}`);
  }
}

console.log(`Logging to ${OUT}. Ctrl+C to stop.`);
record('start', { url: URL_, node: process.version });
connect();
health();
setInterval(health, 2000); // cheap; logs only on a change or every --health-s

process.on('SIGINT', () => {
  endRound('monitor stopped');
  record('stop', { rounds }, `stopped after ${rounds} round(s)`);
  process.exit(0);
});
