// Checks the live chain in practice: game -> hub -> the real Pi and the
// pretend BuzzAir. Run it as ./buzzers.sh check [number of wired buttons].
// It plays short rounds of its own, so not during a game, and with the host
// page closed.
import WebSocket from 'ws';

const { GAME, WIRED, BUZZAIR } = process.env;
const buttons = Number(process.argv[2] ?? 0);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failed = 0;
const check = (name, ok, info = '') => {
  console.log(ok ? 'PASS' : 'FAIL', name, ok ? '' : info);
  failed += !ok;
};
const get = async (path) => (await fetch(`${GAME}/api/buzzer/${path}`, { signal: AbortSignal.timeout(4000) })).json();
async function post(base, path, body) {
  const r = await fetch(`${base}/api/buzzer/${path}`, {
    method: 'POST',
    headers: body ? { 'Content-Type': 'application/json' } : {},
    body: body ? JSON.stringify(body) : undefined,
    signal: AbortSignal.timeout(4000),
  });
  if (!r.ok) throw new Error(`${path} answered ${r.status}`);
  return r.json();
}
const W = '3', A = '12'; // a wired and a BuzzAir number, pressed by software
const wired = () => post(WIRED, `simulate/${W}`);
const air = () => post(BUZZAIR, `simulate/${A}`);

let ws;
try {
  const up = await get('sources').catch(() => ({}));
  if (!up.wired || !up.buzzair) {
    console.log(`Not ready: ${JSON.stringify(up)}. Is the Pi on? Run ./buzzers.sh practice first.`);
    process.exit(1);
  }
  await post(BUZZAIR, 'simulate/0').catch(() => { console.log('Not in practice: run ./buzzers.sh practice first.'); process.exit(1); });
  const now = await get('state');
  if (now.windowState !== 'IDLE') {
    console.log(`A round is open (${now.windowId}). Finish it first.`);
    process.exit(1);
  }

  let got = [];
  ws = new WebSocket(`${GAME.replace(/^http/, 'ws')}/ws/buzzer`);
  ws.on('message', (m) => got.push(JSON.parse(m)));
  await new Promise((r, j) => (ws.on('open', r), ws.on('error', j)));
  await sleep(500);
  const seen = (type) => got.filter((e) => e.type === type).map((e) => e.payload.controllerId).join();
  let n = 0;
  async function round(press, early) {
    const windowId = `hub-check-${++n}`;
    got = [];
    await post(GAME, 'open-window', { windowId, eligibleControllers: early ? [W, A] : [], earlyBuzzPenalty: !!early });
    if (early) { await early(); await sleep(400); }
    await post(GAME, 'arm-window', { windowId });
    await press();
    for (let t = 0; t < 20 && !seen('BUZZ_ACCEPTED'); t++) await sleep(50);
    await sleep(200);
  }

  await round(wired);
  check('a wired press reaches the game and wins', seen('BUZZ_ACCEPTED') === W, seen('BUZZ_ACCEPTED'));
  await round(air);
  check('a BuzzAir press reaches the game and wins', seen('BUZZ_ACCEPTED') === A, seen('BUZZ_ACCEPTED'));
  let one = 0;
  const won = { [W]: 0, [A]: 0 };
  for (let i = 0; i < 20; i++) {
    await round(() => Promise.all(i % 2 ? [wired(), air()] : [air(), wired()]));
    const winner = seen('BUZZ_ACCEPTED');
    if (winner in won) { one++; won[winner]++; }
  }
  check('20 ties: exactly one winner each', one === 20, `${one} of 20`);
  console.log(`     (wired won ${won[W]}, BuzzAir ${won[A]}. Both were pressed by software, so this says nothing about fairness)`);
  await round(wired, air);
  check('too early on BuzzAir: locked out, wired wins', seen('BUZZ_EARLY') === A && seen('BUZZ_ACCEPTED') === W);
  await round(air, wired);
  check('too early on wired: locked out, BuzzAir wins', seen('BUZZ_EARLY') === W && seen('BUZZ_ACCEPTED') === A);
  await post(GAME, 'reset');

  if (buttons > 0) {
    await sleep(300);
    got = [];
    console.log(`Now press each of the ${buttons} wired buttons once. Waiting up to 2 minutes.`);
    const found = new Set();
    for (const end = Date.now() + 120_000; Date.now() < end && found.size < buttons; await sleep(100)) {
      for (const e of got.splice(0)) {
        const id = e.payload?.controllerId;
        if (e.type === 'BUZZ_RECEIVED' && !found.has(id)) { found.add(id); console.log(`     button ${id}`); }
      }
    }
    check(`${buttons} wired buttons seen`, found.size === buttons, `saw ${found.size}: ${[...found]}`);
  }
} catch (e) {
  check('ran to the end', false, e.message);
}
await post(GAME, 'reset').catch(() => {});
ws?.close();
console.log(failed ? `${failed} FAILED` : 'ALL PASS');
process.exit(failed ? 1 : 0);
