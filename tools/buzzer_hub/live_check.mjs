// Checks the live chain (BuzzAir alone, or both through the hub), from a laptop next to the Bridge:
// this laptop -> game server -> relay -> Hive Bridge (judge) -> back.
//   GAME=http://<game server>:3001 node live_check.mjs a [rounds]
//       presses made by software at the Bridge's judge (in both mode, at
//       the Pi's if it is on)
//   ... node live_check.mjs b [count]
//       test presses by every controller over the radio (Hive soak, e2e),
//       counted at the game. No round is open: the Bridge stops a test then
//   ... node live_check.mjs c [seconds]
//       rounds that re-arm by themselves, for people pressing real buttons
// Not during a game. Its rounds are named ba-test-*, which the game ignores.
// Needs Node 22+. BRIDGE is the console (http://buzzair.local).
const { GAME } = process.env;
if (!GAME) { console.log('Set GAME=http://<game server>:3001'); process.exit(1); }
const BR = process.env.BRIDGE ?? 'http://buzzair.local';
const [part = 'a', num] = process.argv.slice(2);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failed = 0;
const check = (n, ok, i = '') => { console.log(ok ? 'PASS' : 'FAIL', n, i); failed += !ok; };
async function post(path, body) {
  const t = performance.now();
  const r = await fetch(`${GAME}/api/buzzer/${path}`, { method: 'POST', ...(body && { headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }), // older game builds hang on an empty {}
    signal: AbortSignal.timeout(6000) });
  const text = await r.text();
  if (!r.ok) throw new Error(`${path}: ${r.status} ${text.slice(0, 80)}`);
  took.push(performance.now() - t);
  return JSON.parse(text);
}
let took = [], got = [];
const q = (a, p) => Math.round([...a].sort((x, y) => x - y)[Math.min(a.length - 1, Math.floor(a.length * p))]);
const st = await (await fetch(`${GAME}/api/buzzer/state`, { signal: AbortSignal.timeout(6000) })).json();
if (st.windowState !== 'IDLE') { console.log('A round is open, not touching it:', st); process.exit(1); }
const ws = new WebSocket(`${GAME.replace(/^http/, 'ws')}/ws/buzzer`);
let dropped = false; ws.onclose = () => (dropped = true);
ws.onmessage = (m) => got.push({ at: performance.now(), ...JSON.parse(m.data) });
await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
await sleep(500);
const seen = (t) => got.filter((e) => e.type === t).map((e) => String(e.payload.controllerId));
const until = async (f, ms = 3000) => { const end = Date.now() + ms; while (!f() && Date.now() < end) await sleep(10); return f(); };
let n = 0;
const open = (eligible = [], penalty = false) => { got = []; return post('open-window', { windowId: `ba-test-${++n}`, eligibleControllers: eligible, earlyBuzzPenalty: penalty }); };
const arm = () => post('arm-window', { windowId: `ba-test-${n}` });
try {
  if (part === 'a') {
    const N = Number(num ?? 40), lat = []; let right = 0, one = 0, reported = 0;
    for (let i = 0; i < N; i++) {
      const id = String((i % 4) + 1);
      await open(); await arm();
      const t = performance.now(); post(`simulate/${id}`).catch(() => {});
      await until(() => seen('BUZZ_ACCEPTED').length);
      const w = got.find((e) => e.type === 'BUZZ_ACCEPTED');
      if (w && String(w.payload.controllerId) === id) { right++; lat.push(w.at - t); }
      await sleep(100); await post('close-window', { windowId: `ba-test-${n}` });
    }
    check(`${N} rounds, right winner every time`, right === N, `${right}; press to result ms median ${q(lat, .5)} p95 ${q(lat, .95)} max ${q(lat, 1)}`);
    for (let i = 0; i < 20; i++) {
      await open(); await arm();
      await Promise.all(['1', '2', '3', '4'].map((c) => post(`simulate/${c}`)));
      await until(() => seen('BUZZ_REJECTED').length >= 3); await sleep(100);
      one += seen('BUZZ_ACCEPTED').length === 1; reported += seen('BUZZ_REJECTED').length === 3;
      await post('close-window', { windowId: `ba-test-${n}` });
    }
    check('20 four-way ties: one winner each', one === 20, one); check('  and the other three reported', reported === 20, reported);
    await open(['1', '2'], true); await post('simulate/1'); await until(() => seen('BUZZ_EARLY').length); await arm();
    await post('simulate/1'); await post('simulate/3'); await post('simulate/2'); await until(() => seen('BUZZ_ACCEPTED').length); await sleep(200);
    check('early press locked out, wrong player refused, right one wins', seen('BUZZ_EARLY').join() === '1' && seen('BUZZ_ACCEPTED').join() === '2', JSON.stringify([seen('BUZZ_EARLY'), seen('BUZZ_REJECTED'), seen('BUZZ_ACCEPTED')]));
  } else if (part === 'c') {
    const end = Date.now() + Number(num ?? 180) * 1000, wins = {}, pressed = {}; let bad = 0;
    console.log('Press each controller now, one at a time, about 3 seconds apart.');
    while (Date.now() < end) {
      await open(); await arm();
      if (await until(() => seen('BUZZ_ACCEPTED').length, end - Date.now())) {
        await sleep(1500); // the winner's lights, and anyone pressing just after
        const w = seen('BUZZ_ACCEPTED'); bad += w.length !== 1; wins[w[0]] = (wins[w[0]] ?? 0) + 1;
        console.log(`  ${w.length === 1 ? 'ok  ' : 'BAD '} round ${n}: controller ${w} wins${seen('BUZZ_REJECTED').length ? `, too late: ${seen('BUZZ_REJECTED')}` : ''}`);
      }
      for (const c of seen('BUZZ_RECEIVED')) pressed[c] = (pressed[c] ?? 0) + 1;
      await post('close-window', { windowId: `ba-test-${n}` });
    }
    check('real presses: one winner in every round', !bad && Object.keys(wins).length > 0, `wins ${JSON.stringify(wins)}, presses ${JSON.stringify(pressed)}`);
  } else {
    const count = Number(num ?? 20), lines = [], ctl = new AbortController();
    const send = async (o) => { const r = await fetch(`${BR}/send`, { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body: JSON.stringify(o) }); if (!r.ok) throw new Error(`send ${r.status} ${await r.text()}`); };
    (async () => { try { let b = ''; const r = await fetch(`${BR}/events?id=live-test`, { signal: ctl.signal, headers: { Accept: 'text/event-stream' } }); const d = new TextDecoder();
      for await (const c of r.body) { b += d.decode(c, { stream: true }); let k; while ((k = b.indexOf('\n')) >= 0) { const l = b.slice(0, k); b = b.slice(k + 1); if (l.startsWith('data:')) try { for (const o of [JSON.parse(l.slice(5))].flat()) if (o.dir === 'in') lines.push(JSON.parse(o.line)); } catch {} } } } catch {} })();
    await sleep(2000);
    await open(); await sleep(1000); await post('close-window', { windowId: `ba-test-${n}` }); await sleep(6000); // wakes resting controllers
    got = []; await send({ buzzair: 'test', mode: 'soak', count, interval_ms: 250, e2e: true });
    await until(() => lines.some((l) => l.buzzair === 'test_result'), count * 400 + 30000); await sleep(3000);
    const res = lines.find((l) => l.buzzair === 'test_result'); ctl.abort();
    const at = {}; for (const e of got) if (e.type === 'BUZZ_RECEIVED') at[e.payload.controllerId] = (at[e.payload.controllerId] ?? 0) + 1;
    if (!res) check('test result from the Hive', false, 'none');
    else { let lost = 0, dup = 0, sent = 0; for (const c of res.controllers) { const g = at[c.id] ?? 0; sent += c.sent; lost += Math.max(0, c.sent - g); dup += Math.max(0, g - c.sent); console.log(`  controller ${c.id}: pressed ${c.sent}, at the Hive ${c.received}, at the game ${g}`); }
      check(`${sent} radio presses reached Brian's game`, sent > 0 && !lost && !dup, `lost ${lost}, extra ${dup}`); }
  }
  console.log(`game commands: ${took.length}, ms median ${q(took, .5)} p95 ${q(took, .95)} max ${q(took, 1)}; link dropped: ${dropped}`);
} catch (e) { check('ran to the end', false, e.message); }
finally { await post('reset').catch((e) => console.log('reset:', e.message)); ws.close(); }
console.log(failed ? `${failed} FAILED` : 'ALL PASS'); process.exit(failed ? 1 : 0);
