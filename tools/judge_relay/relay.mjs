// Stands where the Pi stood, for a judge that lives on Hive Bridge.
//
//   game server --HTTP + WS--> [Pi face]  relay  [hub face] <--WSS-- bridge
//
// The game server needs no change: point JUDGE_URL at the Pi face. The
// bridge dials the hub face over the open internet (Dec 14, 2026: a public
// port on the VPS, no VPN/Funnel/travel router), so the hub face is TLS
// (wss://) whenever a cert is configured — the bearer token must not cross
// a public network in the clear. Settings (environment):
//   HIVE_TOKEN   required; the bridge sends it as a bearer token
//   HUB_HOST/HUB_PORT  bridge side   (127.0.0.1:3003)
//   PI_HOST/PI_PORT    game side     (127.0.0.1:3002, keep this on localhost)
//   GAME_URL           for clock expiry (http://127.0.0.1:3001)
//   HUB_TLS_CERT/HUB_TLS_KEY  PEM paths for the hub face, e.g. a certbot
//     fullchain.pem/privkey.pem. Unset == plain ws:// — only ever safe on
//     127.0.0.1 for a bench test, never over the open internet.
import { timingSafeEqual } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { createServer, request } from 'node:http';
import { createServer as createSecureServer } from 'node:https';
import { WebSocketServer, WebSocket } from 'ws';

const env = process.env;
const TOKEN = env.HIVE_TOKEN;
if (!TOKEN) {
  console.error('Set HIVE_TOKEN.');
  process.exit(1);
}
const HUB = [Number(env.HUB_PORT ?? 3003), env.HUB_HOST ?? '127.0.0.1'];
const PI = [Number(env.PI_PORT ?? 3002), env.PI_HOST ?? '127.0.0.1'];
const GAME = env.GAME_URL ?? 'http://127.0.0.1:3001';
const HUB_TLS_CERT = env.HUB_TLS_CERT;
const HUB_TLS_KEY = env.HUB_TLS_KEY;
if ((HUB_TLS_CERT && !HUB_TLS_KEY) || (HUB_TLS_KEY && !HUB_TLS_CERT)) {
  console.error('Set both HUB_TLS_CERT and HUB_TLS_KEY, or neither.');
  process.exit(1);
}
const REPLY_MS = 2000;
const PING_MS = 5000;

let bridge = null;
let state = { windowId: null, windowState: 'IDLE' };
let nextId = 1;
const waiting = new Map(); // command id -> resolve
const watchers = new Set(); // the game server's /ws/buzzer sockets

const allowed = (header = '') => {
  const a = Buffer.from(header);
  const b = Buffer.from(`Bearer ${TOKEN}`);
  return a.length === b.length && timingSafeEqual(a, b);
};

const event = (type, payload) =>
  JSON.stringify({ type, timestamp: new Date().toISOString(), payload });

function broadcast(text) {
  for (const w of watchers) if (w.readyState === WebSocket.OPEN) w.send(text);
}

function expireClock() {
  const req = request(new URL('/api/game-show/clock/expire', GAME), {
    method: 'POST',
    headers: { 'Content-Length': 0 },
  });
  req.on('error', (e) => console.warn('clock expire:', e.message));
  req.end();
}

function fromBridge(msg) {
  if (msg.judge) {
    const { type, payload } = msg.judge;
    if (type === 'WINDOW_STATE') {
      state = { windowId: payload.windowId, windowState: payload.windowState };
    }
    broadcast(event(type, payload));
  } else if (msg.reply !== undefined) {
    state = msg.state;
    waiting.get(msg.reply)?.(msg.state);
  } else if (msg.event === 'CLOCK_EXPIRED') {
    expireClock();
  }
}

// --- bridge side ----------------------------------------------------------
const hubTls = !!(HUB_TLS_CERT && HUB_TLS_KEY);
if (!hubTls) {
  console.warn(
    'HUB_TLS_CERT/HUB_TLS_KEY not set: the hub face is plain ws://. ' +
      'Fine for a bench test on 127.0.0.1; never point a bridge at this ' +
      'over the open internet without TLS — the bearer token would cross in the clear.',
  );
}
const hubHttp = hubTls
  ? createSecureServer(
      { cert: readFileSync(HUB_TLS_CERT), key: readFileSync(HUB_TLS_KEY) },
      (req, res) => res.writeHead(404).end(),
    )
  : createServer((req, res) => res.writeHead(404).end());
const hub = new WebSocketServer({
  server: hubHttp,
  path: '/ws/hive',
  maxPayload: 8192,
  verifyClient: ({ req }) => allowed(req.headers.authorization),
});
hub.on('connection', (ws) => {
  bridge?.terminate(); // a rebooted bridge replaces its dead socket
  bridge = ws;
  console.log('bridge connected');
  let alive = true;
  ws.on('pong', () => (alive = true));
  const ping = setInterval(() => {
    if (!alive) return ws.terminate();
    alive = false;
    ws.ping();
  }, PING_MS);
  ws.on('message', (raw) => {
    try {
      const msg = JSON.parse(raw.toString()); // a burst arrives as an array
      for (const m of Array.isArray(msg) ? msg : [msg]) fromBridge(m);
    } catch {
      /* not JSON */
    }
  });
  ws.on('error', () => {});
  ws.on('close', () => {
    clearInterval(ping);
    if (bridge !== ws) return;
    bridge = null;
    console.log('bridge disconnected');
    // As when the Pi is unreachable: the game sees the buzzer link drop.
    for (const w of watchers) w.close();
  });
});

// --- game side: what the Pi served ----------------------------------------
function command(cmd, body) {
  return new Promise((resolve) => {
    if (bridge?.readyState !== WebSocket.OPEN) return resolve(null);
    const id = nextId++;
    const done = (value) => {
      clearTimeout(timer);
      waiting.delete(id);
      resolve(value);
    };
    const timer = setTimeout(done, REPLY_MS, null);
    waiting.set(id, done);
    bridge.send(JSON.stringify({ cmd, id, body }));
  });
}

// The same checks as buzzerRoutes.ts.
const checks = {
  'open-window': (b) =>
    b.windowId && Array.isArray(b.eligibleControllers) && typeof b.earlyBuzzPenalty === 'boolean',
  'arm-window': (b) => !!b.windowId,
  'close-window': (b) => !!b.windowId,
  reset: () => true,
  arm: () => true,
  simulate: (b) => !!b.controllerId,
  'led-test': (b) => typeof b.active === 'boolean',
  'led-effect': (b) => typeof b.effect === 'string',
  'led-pixel': (b) => Number.isInteger(b.index) && b.index >= 0,
};

const json = (res, code, value) =>
  res.writeHead(code, { 'Content-Type': 'application/json' }).end(JSON.stringify(value));

const piHttp = createServer((req, res) => {
  let text = '';
  req.on('data', (c) => {
    text += c;
    if (text.length > 4096) req.destroy();
  });
  req.on('end', async () => {
    const [, api, group, name, arg] = req.url.split('?')[0].split('/');
    if (api !== 'api' || group !== 'buzzer') return res.writeHead(404).end();
    if (req.method === 'GET' && name === 'state') {
      return bridge ? json(res, 200, state) : json(res, 503, { error: 'no bridge' });
    }
    if (req.method !== 'POST' || !checks[name]) return res.writeHead(404).end();
    let body;
    try {
      body = text ? JSON.parse(text) : {};
    } catch {
      return json(res, 400, { error: 'not JSON' });
    }
    if (name === 'simulate') body = { controllerId: arg };
    if (!checks[name](body)) return json(res, 400, { error: `bad ${name} request` });
    const reply = await command(name, body);
    if (!reply) return json(res, 503, { error: 'no bridge' });
    if (name === 'led-test') return json(res, 200, { ok: true, active: body.active });
    if (name === 'led-effect') return json(res, 200, { ok: true, effect: body.effect });
    if (name === 'led-pixel') return json(res, 200, { ok: true, index: body.index });
    json(res, 200, reply);
  });
});

const pi = new WebSocketServer({ noServer: true });
piHttp.on('upgrade', (req, socket, head) => {
  if (req.url !== '/ws/buzzer' || !bridge) return socket.destroy();
  pi.handleUpgrade(req, socket, head, (ws) => {
    watchers.add(ws);
    ws.on('close', () => watchers.delete(ws));
    ws.on('error', () => {});
    ws.send(event('WINDOW_STATE', state));
  });
});

hubHttp.listen(...HUB, () =>
  console.log(`bridge side ${hubTls ? 'wss' : 'ws'}://${HUB[1]}:${HUB[0]}/ws/hive`));
piHttp.listen(...PI, () => console.log(`game side   JUDGE_URL=http://${PI[1]}:${PI[0]}`));
