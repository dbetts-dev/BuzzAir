// The hub between Brian's real game server and two sources that behave like
// Thursday's: his own server standing in for the Pi (behind a link we can
// slow, freeze and cut), and our real relay with a pretend Bridge that runs
// his judge.
// Everything runs on spare local ports (3101-3108) from a temporary copy of
// the game, so a live game and its saves on the same machine are untouched.
//   GAME=<game-show checkout, server built>  node hub_test.mjs [parity steps]
// The game needs the early-buzz fix (game-show PR 10). To see the hub with a
// Bridge that doesn't have it yet, point BRIDGE_JUDGE at an older game's
// server/dist/shared/buzzer/judgeController.js.
import { spawn } from 'node:child_process';
import { createServer, connect as dial } from 'node:net';
import { cpSync, existsSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import WebSocket from 'ws';

const here = dirname(fileURLToPath(import.meta.url));
// In game-show this is buzzair/hub, next to the relay; in BuzzAir, tools/.
const RELAY_JS = ['../relay/relay.mjs', '../judge_relay/relay.mjs'].map((p) => join(here, p)).find(existsSync);
const from = process.env.GAME ?? join(here, '../..');
if (!existsSync(join(from, 'server/dist/index.js'))) throw new Error('Set GAME to a game-show checkout with server/dist built.');
const GAME = mkdtempSync(join(tmpdir(), 'buzzer-test-'));
cpSync(join(from, 'server/dist'), join(GAME, 'server/dist'), { recursive: true });
for (const at of ['node_modules', 'server/node_modules']) {
  if (existsSync(join(from, at))) symlinkSync(join(from, at), join(GAME, at));
}
writeFileSync(join(GAME, 'server/package.json'), '{"type":"module"}');
const STEPS = Number(process.argv[2] ?? 400);
const PI = 3101, PI_LINK = 3102, RELAY = 3103, RELAY_HUB = 3104, HUB = 3105, APP = 3106, REF = 3107, HUB_LINK = 3108;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failed = 0;
const check = (name, ok, info = '') => {
  console.log(ok ? 'PASS' : 'FAIL', name, ok ? '' : info);
  failed += !ok;
};

const children = [];
function start(file, cwd, env) {
  const clean = { ...process.env };
  for (const k of ['PORT', 'HUB_HOST', 'PI_HOST', 'HUB_TLS_CERT', 'HUB_TLS_KEY', 'JUDGE_URL', 'WIRED_JUDGE_URL', 'BUZZAIR_JUDGE_URL', 'HUB_JUDGE_URL', 'HARDWARE_SOURCE', 'BIND_ADDR', 'HARDWARE_INPUT', 'GAME_URL']) delete clean[k];
  const c = spawn(process.execPath, [file], { cwd, env: { ...clean, ...env }, stdio: process.env.LOUD ? 'inherit' : 'ignore' });
  children.push(c);
  return c;
}
const game = (port, env = {}) => start('server/dist/index.js', GAME, { PORT: port, ...env });

// The Tailscale link to the Pi.
let delay = 15, frozen = false;
let pipes = new Set();
const link = createServer((a) => {
  const b = dial(PI, '127.0.0.1');
  const pair = { cut: () => (a.destroy(), b.destroy(), pipes.delete(pair)) };
  pipes.add(pair);
  for (const [from, to] of [[a, b], [b, a]]) {
    from.on('data', (d) => setTimeout(() => frozen || to.write(d), delay));
    from.on('error', pair.cut);
    from.on('close', () => setTimeout(pair.cut, delay));
  }
}).listen(PI_LINK, '127.0.0.1');
const cut = () => [...pipes].forEach((p) => p.cut());

const hubPipes = new Set();
createServer((a) => {
  const b = dial(HUB, '127.0.0.1');
  const cut = () => { a.destroy(); b.destroy(); hubPipes.delete(cut); };
  hubPipes.add(cut);
  a.on('error', cut).on('close', cut).pipe(b);
  b.on('error', cut).on('close', cut).pipe(a);
}).listen(HUB_LINK, '127.0.0.1');

// The Bridge: his judge, 20 ms away, on the relay's own protocol.
const quiet = console.log;
const { JudgeController } = await import(pathToFileURL(process.env.BRIDGE_JUDGE ?? join(GAME, 'server/dist/shared/buzzer/judgeController.js')));
let bridge = null, judge;
const { warn } = console;
const muted = (fn) => { console.log = console.warn = () => {}; try { fn(); } finally { console.log = quiet; console.warn = warn; } };
async function bridgeOn() {
  judge = new JudgeController();
  bridge = new WebSocket(`ws://127.0.0.1:${RELAY_HUB}/ws/hive`, { headers: { Authorization: 'Bearer t' } });
  const ws = bridge;
  const up = (o) => { const t = JSON.stringify(o); setTimeout(() => ws.readyState === 1 && ws.send(t), 20); };
  judge.onEvent(({ type, payload }) => up({ judge: { type, payload } }));
  ws.on('message', (m) => setTimeout(() => muted(() => {
    const { cmd, id, body } = JSON.parse(m);
    if (cmd === 'open-window') judge.openWindow(body);
    if (cmd === 'arm-window') judge.armWindow(body.windowId);
    if (cmd === 'close-window') judge.closeWindow(body.windowId);
    if (cmd === 'reset') judge.reset();
    if (cmd === 'simulate') judge.receiveBuzz(body.controllerId);
    up({ reply: id, state: judge.getWindowState() });
  }), 20));
  await new Promise((r, j) => (ws.on('open', r), ws.on('error', j)));
}
const air = (id) => muted(() => judge.receiveBuzz(id)); // a BuzzAir press
const post = async (port, path, body) => {
  const r = await fetch(`http://127.0.0.1:${port}/api/buzzer/${path}`, {
    method: 'POST',
    headers: body ? { 'Content-Type': 'application/json' } : {},
    body: body ? JSON.stringify(body) : undefined,
  });
  return `${r.status} ${await r.text()}`;
};
const wired = (id) => post(PI, `simulate/${id}`); // a wired press, at the Pi

function listen(port) {
  return new Promise((resolve, reject) => {
    const got = [];
    const ws = new WebSocket(`ws://127.0.0.1:${port}/ws/buzzer`);
    ws.got = got;
    ws.on('message', (m) => got.push(JSON.parse(m)));
    ws.on('open', () => resolve(ws));
    ws.on('error', reject);
  });
}
const sources = async () => (await fetch(`http://127.0.0.1:${APP}/api/buzzer/sources`)).json();
const selection = async (source) => {
  const response = await fetch(`http://127.0.0.1:${APP}/api/buzzer-source`, source === undefined ? {} : {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ source }),
  });
  return { code: response.status, ...await response.json() };
};
const until = async (fn, ms = 12000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await fn().catch(() => false)) return true;
  return false;
};

try {
  game(PI);
  start(RELAY_JS, dirname(RELAY_JS), { HIVE_TOKEN: 't', HUB_PORT: RELAY_HUB, PI_PORT: RELAY, GAME_URL: `http://127.0.0.1:${APP}` });
  let hub = start(join(here, 'hub.mjs'), here, { HUB_PORT: HUB, SOURCES: `wired=http://127.0.0.1:${PI_LINK},buzzair=http://127.0.0.1:${RELAY}` });
  const hubUrl = `http://127.0.0.1:${HUB_LINK}`;
  game(APP, {
    JUDGE_URL: hubUrl,
    HUB_JUDGE_URL: hubUrl,
    WIRED_JUDGE_URL: `http://127.0.0.1:${PI_LINK}`,
    BUZZAIR_JUDGE_URL: `http://127.0.0.1:${RELAY}`,
  });
  game(REF);
  await sleep(3000);
  await bridgeOn();
  check('both sources connect', await until(async () => { const s = await sources(); return s.wired && s.buzzair; }));

  let host = await listen(APP); // the host page
  await sleep(300);
  let n = 0;
  const seen = (type) => host.got.filter((e) => e.type === type).map((e) => e.payload.controllerId);
  // One round through Brian's server; returns the window id.
  let slowest = 0; // the longest a command of the last round took, ms
  async function round(presses, { eligible = [], penalty = false, early } = {}) {
    const windowId = `t-${++n}`;
    host.got.length = 0;
    let from = Date.now();
    const a = await post(APP, 'open-window', { windowId, eligibleControllers: eligible, earlyBuzzPenalty: penalty });
    slowest = Date.now() - from;
    if (early) { await early(); await sleep(150); }
    from = Date.now();
    const b = await post(APP, 'arm-window', { windowId });
    slowest = Math.max(slowest, Date.now() - from);
    if (!a.startsWith('200') || !b.includes('ARMED')) throw new Error(`round did not arm: ${a} ${b}`);
    await presses();
    await sleep(250);
    return windowId;
  }

  await round(() => wired('3'));
  check('both on: a wired press wins', seen('BUZZ_ACCEPTED').join() === '3', JSON.stringify(host.got));
  check('  and the BuzzAir side is closed (lights off)', judge.getWindowState().windowState === 'IDLE');
  await round(() => air('12'));
  check('both on: a BuzzAir press wins', seen('BUZZ_ACCEPTED').join() === '12', JSON.stringify(host.got));
  check('  and the wired side is closed', (await (await fetch(`http://127.0.0.1:${PI}/api/buzzer/state`)).json()).windowState === 'IDLE');

  let one = 0, told = 0;
  for (let i = 0; i < 100; i++) {
    await round(async () => {
      const gap = (i % 11) - 5; // -5 to +5 ms apart, both ways
      const w = async () => (gap > 0 && (await sleep(gap)), wired('3'));
      const a = async () => (gap < 0 && (await sleep(-gap)), air('12'));
      await Promise.all([w(), a()]);
    });
    one += seen('BUZZ_ACCEPTED').length === 1;
    told += seen('BUZZ_REJECTED').length === 1;
  }
  check('100 near ties: exactly one winner each time', one === 100, one);
  check('100 near ties: the loser is reported each time', told === 100, told);

  await round(() => (wired('5'), air('12')), { eligible: ['5', '12'], penalty: true, early: () => air('12') });
  check('early BuzzAir press is penalised, wired wins', seen('BUZZ_EARLY').join() === '12' && seen('BUZZ_ACCEPTED').join() === '5', JSON.stringify(host.got));
  await round(() => (wired('5'), air('12')), { eligible: ['5', '12'], penalty: true, early: () => wired('5') });
  check('early wired press is penalised, BuzzAir wins', seen('BUZZ_EARLY').join() === '5' && seen('BUZZ_ACCEPTED').join() === '12', JSON.stringify(host.got));
  await round(() => (wired('3'), air('11')), { eligible: ['12'] });
  check('ineligible controllers cannot win on either side', !seen('BUZZ_ACCEPTED').length);

  // The same number on both kinds is the same player.
  await round(() => wired('3'));
  const byWire = seen('BUZZ_ACCEPTED').join();
  await round(() => air('3'));
  check('shared number: 3 wins on wired, and 3 wins on BuzzAir', byWire === '3' && seen('BUZZ_ACCEPTED').join() === '3');
  one = 0;
  for (let i = 0; i < 20; i++) {
    await round(() => Promise.all([wired('3'), air('3')]));
    one += seen('BUZZ_ACCEPTED').join() === '3';
  }
  check('shared number: both 3s together, 20 times: one buzz for player 3', one === 20, one);
  await round(async () => { await wired('3'); air('3'); await sleep(150); air('4'); }, { eligible: ['4', '5'] });
  check('shared number: after a wrong answer neither 3 can win, 4 can', seen('BUZZ_ACCEPTED').join() === '4', JSON.stringify(host.got));
  for (const [name, first, second] of [['BuzzAir', air, wired], ['wired', wired, air]]) {
    const body = { eligible: ['3', '4'], penalty: true, early: () => first('3') };
    await round(async () => { await second('3'); await sleep(400); await second('4'); }, body);
    check(`shared number: early on ${name} locks out the other 3 too, 4 still wins there`, seen('BUZZ_EARLY').join() === '3' && seen('BUZZ_ACCEPTED').join() === '4', JSON.stringify(host.got));
    await round(async () => { await second('3'); await first('4'); }, body);
    check('  and 4 wins right after, on the other kind', seen('BUZZ_ACCEPTED').join() === '4', JSON.stringify(host.got));
    await round(() => second('3'), { ...body, eligible: ['3'] });
    check('  and with no one left, no one wins', !seen('BUZZ_ACCEPTED').length, JSON.stringify(host.got));
  }

  // A window for everyone: an early press costs that player the round, and
  // only that player, whichever kind of buzzer it came from.
  const lockedOut = () => host.got.filter((e) => e.type === 'WINDOW_STATE').at(-1).payload.lockedOutControllers?.join();
  for (const [name, first, second] of [['BuzzAir', air, wired], ['wired', wired, air]]) {
    const body = { penalty: true, early: () => first('3') };
    await round(async () => { await first('3'); await sleep(150); await first('4'); }, body);
    check(`everyone may buzz: early on ${name} is out, 4 wins there`, seen('BUZZ_EARLY').join() === '3' && seen('BUZZ_ACCEPTED').join() === '4' && lockedOut() === '3', JSON.stringify(host.got));
    await round(async () => { await second('3'); await sleep(400); await second('4'); }, body);
    check('  the other 3 is out too, and 4 wins there', seen('BUZZ_EARLY').join() === '3' && seen('BUZZ_ACCEPTED').join() === '4', JSON.stringify(host.got));
    await round(() => second('4'), { penalty: true, early: async () => { await first('3'); await sleep(100); await second('3'); } });
    check('  early on both kinds is one penalty', seen('BUZZ_EARLY').join() === '3' && seen('BUZZ_ACCEPTED').join() === '4', JSON.stringify(host.got));
  }
  await round(() => air('3'), { early: () => air('3') });
  check('everyone may buzz, no penalty: an early press costs nothing', !seen('BUZZ_EARLY').length && seen('BUZZ_ACCEPTED').join() === '3', JSON.stringify(host.got));
  await round(async () => { await wired('1'); air('2'); await sleep(300); await wired('1'); air('3'); }, { eligible: ['3', '4'], penalty: true, early: async () => { await wired('3'); air('4'); } });
  check('everyone on the list was early: no one wins, listed or not', !seen('BUZZ_ACCEPTED').length && seen('BUZZ_EARLY').sort().join() === '3,4', JSON.stringify(host.got));
  // It drops out and comes back into that round: still out.
  for (const eligible of [[], ['3']]) {
    await round(async () => {
      bridge.terminate();
      await until(async () => !(await sources()).buzzair);
      await bridgeOn();
      await until(async () => (await sources()).buzzair);
      await sleep(200);
      air('3');
      await sleep(300);
      air('3');
    }, { eligible, penalty: true, early: () => air('3') });
    check(`a Bridge that reconnects doesn't let an early 3 back in (${eligible.length ? 'listed' : 'everyone'})`, !seen('BUZZ_ACCEPTED').length, JSON.stringify(host.got));
  }

  // The Bridge drops out.
  bridge.terminate();
  await until(async () => !(await sources()).buzzair);
  const partial = await selection();
  check('source status distinguishes an offline Bridge and a partial hub',
    partial.statuses.buzzair.detail === 'Bridge offline' && partial.statuses.both.detail === 'Wired only', partial);
  await round(() => wired('4'));
  check('BuzzAir off: wired still plays', seen('BUZZ_ACCEPTED').join() === '4');
  // It comes back into an armed round.
  await round(async () => { await bridgeOn(); await until(async () => (await sources()).buzzair); await sleep(200); air('12'); });
  check('BuzzAir back in mid-round: its press wins', seen('BUZZ_ACCEPTED').join() === '12', JSON.stringify(host.got));

  cut(); frozen = true; // the Pi vanishes without a goodbye
  check('Pi frozen: noticed', await until(async () => !(await sources()).wired));
  let t = Date.now();
  await round(() => air('14'));
  check('Pi gone: BuzzAir plays, no delay', seen('BUZZ_ACCEPTED').join() === '14' && Date.now() - t < 1000, Date.now() - t);
  frozen = false; cut();
  check('Pi back: rejoins by itself', await until(async () => (await sources()).wired));
  await round(() => wired('2'));
  check('Pi back: wired wins', seen('BUZZ_ACCEPTED').join() === '2');

  // Frozen in the middle of a round, before it is noticed.
  frozen = true;
  await round(() => air('15'));
  // The game gives up on a command after 2 s.
  check('Pi freezes mid-game: the round still arms, each command well under 2 s', seen('BUZZ_ACCEPTED').join() === '15' && slowest < 1500, `${slowest} ms`);
  console.log(`  slowest command: ${slowest} ms`);
  bridge.terminate();
  await until(async () => { const s = await sources(); return !s.buzzair && !s.wired; });
  check('nothing connected: the game gets 503', (await post(APP, 'reset')).startsWith('503'));
  const offline = await selection();
  check('the hub is offline when neither source can play', !offline.statuses.both.connected, offline);
  frozen = false; cut();
  await bridgeOn();
  await until(async () => { const s = await sources(); return s.buzzair && s.wired; });

  hub.kill(); await sleep(500);
  hub = start(join(here, 'hub.mjs'), here, { HUB_PORT: HUB, SOURCES: `wired=http://127.0.0.1:${PI_LINK},buzzair=http://127.0.0.1:${RELAY}` });
  await until(async () => { const s = await sources(); return s.buzzair && s.wired; });
  await sleep(500);
  host = await listen(APP); await sleep(300);
  await round(() => air('13'));
  check('hub restarted: play goes on', seen('BUZZ_ACCEPTED').join() === '13');

  // Parity: with one source, the game sees what his own judge would say.
  bridge.terminate();
  await until(async () => !(await sources()).buzzair);
  delay = 1;
  await post(APP, 'reset'); await post(REF, 'reset');
  await sleep(300);
  const ref = await listen(REF), via = await listen(APP);
  await sleep(300);
  ref.got.length = via.got.length = 0;
  let seed = 7, replies = 0;
  const rand = (k) => (seed = (seed * 48271) % 2147483647) % k;
  const ids = ['1', '2', '3', '4', '5', '6'];
  for (let i = 0; i < STEPS; i++) {
    const windowId = `p-${rand(2)}`;
    const k = rand(10);
    const [path, body] =
      k < 2 ? ['open-window', { windowId, eligibleControllers: rand(3) ? ids.filter(() => rand(2)) : [], earlyBuzzPenalty: !!rand(2), ...(rand(3) ? {} : { isSteal: true }) }]
      : k < 4 ? ['arm-window', { windowId }]
      : k < 8 ? [`simulate/${ids[rand(6)]}`]
      : k < 9 ? ['close-window', { windowId }] : [rand(2) ? 'reset' : 'arm'];
    const a = await post(REF, path, body);
    const b = await post(APP, path, body);
    // Let the press events land on both before the next command (a busy
    // machine can take longer; a missing event still fails below).
    await sleep(12);
    for (let t = 0; t < 40 && ref.got.length !== via.got.length; t++) await sleep(5);
    if (path.startsWith('simulate')) continue; // its reply races its events
    if (a !== b && replies++ < 3) console.log('  reply differs', path, a, b);
  }
  await sleep(500);
  const strip = (l) => l.map(({ type, payload }) => { const p = { ...payload }; delete p.elapsedMs; return `${type} ${JSON.stringify(p, Object.keys(p).sort())}`; });
  const x = strip(ref.got), y = strip(via.got);
  const at = x.findIndex((e, i) => e !== y[i]);
  check(`parity: ${STEPS} commands, ${x.length} events, same as his own judge`, at < 0 && x.length === y.length && !replies,
    `event ${at}: ${x.slice(at - 2, at + 2)} | ${y.slice(at - 2, at + 2)}; ${x.length}/${y.length}; replies ${replies}`);

  await bridgeOn();
  await until(async () => (await sources()).buzzair);
  await post(APP, 'reset');
  const initial = await selection();
  check('the configured hub starts selected with all sources connected',
    initial.source === 'both' && initial.activeUrl === hubUrl && Object.values(initial.statuses).every(s => s.connected), initial);
  check('invalid source is rejected without changing the routing',
    (await selection('invalid')).code === 400 && (await selection()).source === 'both');
  async function switchTo(source) {
    const closed = new Promise(resolve => host.once('close', resolve));
    const result = await selection(source);
    check(`switch to ${source} closes the old host socket`,
      result.source === source && await Promise.race([closed, sleep(1500)]) === 1012, result);
    host = await listen(APP);
  }
  await switchTo('buzzair');
  await round(() => air('12'));
  check('BuzzAir selection routes HTTP and WebSocket traffic to the relay', seen('BUZZ_ACCEPTED').join() === '12');
  await switchTo('wired');
  await round(() => wired('3'));
  check('Wired selection routes HTTP and WebSocket traffic to the Pi', seen('BUZZ_ACCEPTED').join() === '3');
  await switchTo('both');
  await round(() => air('12'));
  check('Both can be reselected without restarting the game', seen('BUZZ_ACCEPTED').join() === '12');

  const reconnectWindow = { windowId: 'watcher-reconnect-round', eligibleControllers: ['3'], earlyBuzzPenalty: false };
  check('Both arms a round before its watchers disconnect',
    (await post(APP, 'open-window', reconnectWindow)).startsWith('200') &&
    (await post(APP, 'arm-window', { windowId: reconnectWindow.windowId })).includes('ARMED'));
  const watcherClosed = new Promise(resolve => host.once('close', () => resolve(true)));
  for (const disconnect of hubPipes) disconnect();
  check('the host connection drops without changing the selected source',
    await Promise.race([watcherClosed, sleep(1500)]) && (await selection()).source === 'both');
  host = await listen(APP);
  check('the reconnected watcher sees the same armed Both round', await until(async () =>
    host.got.some(e => e.type === 'WINDOW_STATE' &&
      e.payload.windowId === reconnectWindow.windowId && e.payload.windowState === 'ARMED'), 1500), host.got);
  await wired('3');
  check('a buzz still wins the Both round after watcher reconnect',
    await until(async () => seen('BUZZ_ACCEPTED').join() === '3', 1500), host.got);

  const staleWindow = { windowId: 'old-hub-round', eligibleControllers: ['4'], earlyBuzzPenalty: false };
  check('the hub has an armed window before switching away',
    (await post(APP, 'open-window', staleWindow)).startsWith('200') &&
    (await post(APP, 'arm-window', { windowId: staleWindow.windowId })).includes('ARMED'));
  await switchTo('wired');
  const liveWindow = { windowId: 'direct-wired-round', eligibleControllers: ['3'], earlyBuzzPenalty: false };
  check('the direct wired round arms before the hub loses its connection',
    (await post(APP, 'open-window', liveWindow)).startsWith('200') &&
    (await post(APP, 'arm-window', { windowId: liveWindow.windowId })).includes('ARMED'));
  const hubSources = async () => (await fetch(`${hubUrl}/api/buzzer/sources`)).json();
  cut();
  check('the inactive hub notices the wired source drop', await until(async () => !(await hubSources()).wired));
  check('the inactive hub reports the reconnected wired source', await until(async () => (await hubSources()).wired));
  await sleep(300); // let any reconnect commands reach the judge
  const wiredState = await (await fetch(`http://127.0.0.1:${APP}/api/buzzer/state`)).json();
  check('an inactive hub reconnect does not change the live wired window',
    wiredState.windowId === liveWindow.windowId && wiredState.windowState === 'ARMED', wiredState);
  air('4');
  check('the unselected BuzzAir judge accepts the press on its old window',
    judge.getWindowState().windowState === 'LOCKED', judge.getWindowState());
  await sleep(150); // let the relay forward the press to the inactive hub
  const hubState = await (await fetch(`${hubUrl}/api/buzzer/state`)).json();
  check('the inactive hub ignores the accepted buzz',
    hubState.windowId === staleWindow.windowId && hubState.windowState === 'ARMED', hubState);
  host = await listen(APP);
  check('the host reconnects to the live wired window', await until(async () =>
    host.got.some(e => e.type === 'WINDOW_STATE' && e.payload.windowId === liveWindow.windowId), 1500), host.got);
  const press = await wired('3');
  check('the direct wired round still accepts a buzz',
    await until(async () => seen('BUZZ_ACCEPTED').join() === '3', 1500), { press, events: host.got });
} catch (e) {
  check('ran to the end', false, e.stack);
} finally {
  for (const c of children) c.kill();
  await sleep(300);
  rmSync(GAME, { recursive: true, force: true });
}
console.log(failed ? `${failed} FAILED` : 'ALL PASS');
process.exit(failed ? 1 : 0);
