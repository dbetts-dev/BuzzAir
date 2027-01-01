// One JUDGE_URL for wired buzzers, BuzzAir, or both at once.
//
//                                 /--> Brian's Pi    (wired buzzers + judge)
//   game server --HTTP + WS--> hub
//                                 \--> judge relay   (Bridge judge + BuzzAir)
//
// The game server, the Pi and the relay are unchanged. Each source keeps
// judging its own controllers; the hub sends every command to all of them
// and takes the first BUZZ_ACCEPTED it receives. The others are closed.
// A source that is off or drops out is skipped, and joins again (into the
// open window, if there is one) when it comes back.
//
// Settings (environment):
//   SOURCES   required: name=url,name=url
//             wired=http://<pi>:3001,buzzair=http://127.0.0.1:3002
//   HUB_HOST/HUB_PORT  where the game server finds it (127.0.0.1:3004)
import { createServer } from 'node:http';
import { WebSocketServer, WebSocket } from 'ws';

const env = process.env;
const HOST = env.HUB_HOST ?? '127.0.0.1';
const PORT = Number(env.HUB_PORT ?? 3004);
const RETRY_MS = 2000; // between tries to reach a source
const PING_MS = 2000; // a source that misses one ping is dropped
const COMMAND_MS = 1500; // a source this slow to answer is dropped
const WAIT_MS = 500; // the longest a slow source holds up the others

const log = (...a) => console.log(new Date().toISOString(), ...a);

const sources = (env.SOURCES ?? '').split(',').filter(Boolean).map((s) => {
  const at = s.indexOf('=');
  const url = new URL(s.slice(at + 1).trim());
  if (at < 1 || url.protocol !== 'http:') throw new Error(`bad source: ${s}`);
  return { name: s.slice(0, at).trim(), url: url.origin, ws: null, up: false, queue: Promise.resolve() };
});
if (!sources.length) {
  console.error('Set SOURCES, e.g. wired=http://pi:3001,buzzair=http://127.0.0.1:3002');
  process.exit(1);
}
const live = () => sources.filter((s) => s.up);

// --- the round, as the game sees it -----------------------------------------
// Same events, fields and order as the game's own judgeController.ts.
let win = null; // {id, eligible, penalty, steal, state}
let opening = null; // {id, held}: an open-window on its way to the sources
const watchers = new Set(); // the game server's /ws/buzzer sockets

const event = (type, payload) =>
  JSON.stringify({ type, timestamp: new Date().toISOString(), payload });

function emit(type, payload) {
  const text = event(type, payload);
  for (const w of watchers) if (w.readyState === WebSocket.OPEN) w.send(text);
}

const state = () => ({ windowId: win?.id ?? null, windowState: win?.state ?? 'IDLE' });

function emitState() {
  const listed = !!win?.eligible.length;
  emit('WINDOW_STATE', {
    ...state(),
    ...(listed ? { eligibleControllers: win.eligible } : {}),
    isSteal: !!win?.steal || listed,
    earlyBuzzPenalty: win?.penalty ?? false,
  });
}

function arm() {
  if (win?.state !== 'WAITING') return;
  win.state = 'ARMED';
  emit('READY');
  emitState();
}

function close() {
  emit('WINDOW_CLOSED', { windowId: win.id });
  win = null;
}

// The game's commands take effect one at a time, in the order they came.
let turn = Promise.resolve();
const inTurn = (fn) => (turn = turn.then(fn, fn));

// --- sources ------------------------------------------------------------------
async function post(source, path, body) {
  const r = await fetch(`${source.url}/api/buzzer/${path}`, {
    method: 'POST',
    headers: body ? { 'Content-Type': 'application/json' } : {},
    body: body ? JSON.stringify(body) : undefined,
    signal: AbortSignal.timeout(COMMAND_MS),
  });
  await r.arrayBuffer();
  if (!r.ok) throw new Error(`${path} answered ${r.status}`);
}

// Commands to one source go strictly in order. One that fails leaves that
// source in an unknown state, so it is dropped and joins afresh.
function tell(source, path, body) {
  const ws = source.ws;
  const done = source.queue.then(async () => {
    if (source.ws !== ws || !source.up) return false;
    try {
      await post(source, path, body);
      return true;
    } catch (e) {
      log(`${source.name}: ${path} failed (${e.message}), rejoining`);
      ws.terminate();
      return false;
    }
  });
  source.queue = done;
  return done;
}

// Tell every live source. Resolves once all have answered (or WAIT_MS after
// the first did), with whether any of them took it.
function tellAll(path, body, to = live()) {
  return new Promise((resolve) => {
    let left = to.length;
    let ok = false;
    if (!left) return resolve(false);
    for (const s of to) {
      tell(s, path, body).then((good) => {
        if (good && !ok) {
          ok = true;
          setTimeout(resolve, WAIT_MS, true).unref();
        }
        if (--left === 0) resolve(ok);
      });
    }
  });
}

const openBody = () => ({
  windowId: win.id,
  eligibleControllers: win.eligible,
  earlyBuzzPenalty: win.penalty,
  ...(win.steal ? { isSteal: true } : {}),
});

function fromSource(source, { type, payload: p }) {
  if (watchers.size === 0) return;
  if (type === 'BUZZ_RECEIVED') return emit(type, p);
  if (type === 'BUZZ_REJECTED') return emit(type, p);
  if (opening && opening.id === p?.windowId && (type === 'BUZZ_EARLY' || type === 'BUZZ_ACCEPTED')) {
    return opening.held.push([source, { type, payload: p }]);
  }
  if (type === 'BUZZ_EARLY') {
    if (win?.id !== p.windowId) return;
    win.eligible = win.eligible.filter((c) => c !== p.controllerId);
    win.early.push(`${source.name} ${p.controllerId}`);
    emit(type, p);
    return emitState();
  }
  if (type !== 'BUZZ_ACCEPTED') return; // the hub makes the window events
  if (win?.id !== p.windowId || win.state === 'LOCKED') {
    // Another source won a moment earlier, or the game has moved on.
    log(`${source.name}: ${p.controllerId} was too late`);
    return emit('BUZZ_REJECTED', {
      windowId: win?.id ?? null,
      controllerId: p.controllerId,
      reason: win ? 'LOCKED' : 'DISABLED',
    });
  }
  // The same number can be on both sources. A source knows only the early
  // presses made on it, so a player it lets in may be locked out already.
  const early = win.early.filter((e) => e.endsWith(` ${p.controllerId}`));
  if (early.length && !early.includes(`${source.name} ${p.controllerId}`)) {
    log(`${source.name}: ${p.controllerId} was locked out, reopening`);
    emit('BUZZ_REJECTED', { windowId: p.windowId, controllerId: p.controllerId, reason: 'INELIGIBLE' });
    inTurn(() => {
      if (watchers.size === 0 || win?.id !== p.windowId || win.state === 'LOCKED') return;
      // An empty list would let everyone in; here it means no one is left.
      if (!win.eligible.length) return void tell(source, 'close-window', { windowId: win.id });
      tell(source, 'open-window', openBody());
      if (win.state === 'ARMED') tell(source, 'arm-window', { windowId: win.id });
    });
    return;
  }
  arm(); // its press can overtake its answer to arm-window
  win.state = 'LOCKED';
  log(`${source.name}: ${p.controllerId} wins ${p.windowId}`);
  emit(type, p);
  emitState();
  // Clears the lights on the others, a too-late "winner" included.
  for (const s of live()) if (s !== source) tell(s, 'close-window', { windowId: p.windowId });
}

function connect(source) {
  const ws = new WebSocket(`${source.url.replace(/^http/, 'ws')}/ws/buzzer`, {
    perMessageDeflate: false,
    handshakeTimeout: 5000,
  });
  source.ws = ws;
  let alive = true;
  let ping;
  ws.on('open', () => {
    ping = setInterval(() => {
      if (!alive) return ws.terminate();
      alive = false;
      ws.ping();
    }, PING_MS);
    // Between two commands, so it can't miss one: bring it to where the
    // round is now.
    inTurn(() => {
      if (source.ws !== ws || ws.readyState !== WebSocket.OPEN) return;
      source.up = true;
      log(`${source.name}: connected`);
      if (watchers.size === 0) return;
      if (win && win.state !== 'LOCKED') {
        tell(source, 'open-window', openBody());
        if (win.state === 'ARMED') tell(source, 'arm-window', { windowId: win.id });
      } else {
        tell(source, 'reset');
      }
    });
  });
  ws.on('pong', () => (alive = true));
  ws.on('message', (raw) => {
    try {
      fromSource(source, JSON.parse(raw.toString()));
    } catch (e) {
      log(`${source.name}: ignored a message (${e.message})`);
    }
  });
  ws.on('error', () => {}); // 'close' follows
  ws.on('close', () => {
    clearInterval(ping);
    if (source.up) log(`${source.name}: disconnected`);
    source.up = false;
    setTimeout(connect, RETRY_MS, source);
  });
}

// --- game side: what the Pi served ----------------------------------------
// The same checks as buzzerRoutes.ts.
const checks = {
  'open-window': (b) =>
    !!b.windowId && Array.isArray(b.eligibleControllers) && typeof b.earlyBuzzPenalty === 'boolean',
  'arm-window': (b) => !!b.windowId,
  'close-window': (b) => !!b.windowId,
  reset: () => true,
  arm: () => true,
  'led-test': (b) => typeof b.active === 'boolean',
  'led-effect': (b) => typeof b.effect === 'string',
  'led-pixel': (b) => Number.isInteger(b.index) && b.index >= 0,
};

async function openWindow(b) {
  opening = { id: b.windowId, held: [] };
  const ok = await tellAll('open-window', b);
  const { held } = opening;
  opening = null;
  if (!ok) return false;
  if (win) close();
  win = {
    id: b.windowId,
    eligible: b.eligibleControllers.map(String),
    penalty: b.earlyBuzzPenalty,
    steal: !!b.isSteal,
    early: [], // "source id" of each early press
    state: 'WAITING',
  };
  emitState();
  for (const h of held) fromSource(...h);
  return true;
}

async function armWindow(windowId) {
  const ok = await tellAll('arm-window', { windowId });
  if (ok && win?.id === windowId) arm();
  return ok;
}

const run = {
  'open-window': openWindow,
  'arm-window': (b) => armWindow(b.windowId),
  'close-window': async (b) => {
    const ok = await tellAll('close-window', { windowId: b.windowId });
    if (ok && win?.id === b.windowId) {
      close();
      emitState();
    }
    return ok;
  },
  reset: async () => {
    const ok = await tellAll('reset');
    if (!ok) return false;
    if (win) close();
    emit('RESET');
    emitState();
    return true;
  },
  arm: async () =>
    (await openWindow({ windowId: 'legacy-arm', eligibleControllers: [], earlyBuzzPenalty: false })) &&
    armWindow('legacy-arm'),
};

const json = (res, code, value) =>
  res.writeHead(code, { 'Content-Type': 'application/json' }).end(JSON.stringify(value));

const http = createServer((req, res) => {
  let text = '';
  req.on('data', (c) => {
    text += c;
    if (text.length > 4096) req.destroy();
  });
  req.on('end', async () => {
    const [, api, group, name, arg] = req.url.split('?')[0].split('/');
    if (api !== 'api' || group !== 'buzzer') return res.writeHead(404).end();
    if (req.method === 'GET' && name === 'state') {
      return live().length ? json(res, 200, state()) : json(res, 503, { error: 'no buzzers connected' });
    }
    if (req.method === 'GET' && name === 'sources') {
      return json(res, 200, Object.fromEntries(sources.map((s) => [s.name, s.up])));
    }
    if (req.method !== 'POST') return res.writeHead(404).end();
    let b;
    try {
      b = text ? JSON.parse(text) : {};
    } catch {
      return json(res, 400, { error: 'not JSON' });
    }
    if (name === 'simulate' && arg) {
      // Diagnostics: a press on the first source that is up.
      const [first] = live();
      const ok = first && (await tell(first, `simulate/${encodeURIComponent(decodeURIComponent(arg))}`));
      return ok ? json(res, 200, state()) : json(res, 503, { error: 'no buzzers connected' });
    }
    if (!Object.hasOwn(checks, name)) return res.writeHead(404).end();
    if (!checks[name](b)) return json(res, 400, { error: `bad ${name} request` });
    if (!run[name]) {
      // Lights: never hold up the round for them.
      if (!live().length) return json(res, 503, { error: 'no buzzers connected' });
      for (const s of live()) post(s, name, b).catch(() => {});
      return json(res, 200, { ok: true, ...b });
    }
    const ok = await inTurn(() => run[name](b));
    return ok ? json(res, 200, state()) : json(res, 503, { error: 'no buzzers connected' });
  });
});

const game = new WebSocketServer({ noServer: true });
http.on('upgrade', (req, socket, head) => {
  if (req.url !== '/ws/buzzer') return socket.destroy();
  game.handleUpgrade(req, socket, head, (ws) => {
    watchers.add(ws);
    ws.on('close', () => watchers.delete(ws));
    ws.on('error', () => {});
    ws.send(event('WINDOW_STATE', state()));
  });
});

for (const s of sources) connect(s);
http.listen(PORT, HOST, () =>
  log(`JUDGE_URL=http://${HOST}:${PORT}  sources: ${sources.map((s) => `${s.name}=${s.url}`).join(', ')}`));
