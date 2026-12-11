// The relay between a real game server and a pretend bridge, all on this
// machine. Start the game server with JUDGE_URL=http://127.0.0.1:3002 on
// port 3011, then: node relay_test.mjs   (it starts the relay itself)
import { spawn } from 'node:child_process';
import { createServer } from 'node:http';
import WebSocket from 'ws';

const TOKEN = 'test-token';
const GAME = 'http://127.0.0.1:3011';
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failed = 0;
const check = (name, ok, info = '') => {
  console.log(ok ? 'PASS' : 'FAIL', name, info);
  failed += !ok;
};

let expired = 0; // stands in for the game's clock endpoint
const clock = createServer((req, res) => {
  expired += req.url === '/api/game-show/clock/expire' && req.method === 'POST';
  res.end();
}).listen(3099);

const relay = spawn(process.execPath, ['relay.mjs'], {
  env: { ...process.env, HIVE_TOKEN: TOKEN, GAME_URL: 'http://127.0.0.1:3099' },
  stdio: 'inherit',
});

const post = async (path, body) => {
  const r = await fetch(`${GAME}/api/buzzer/${path}`, {
    method: 'POST',
    headers: body ? { 'Content-Type': 'application/json' } : {},
    body: body ? JSON.stringify(body) : undefined,
  });
  return [r.status, await r.text()];
};

function connect(token) {
  return new Promise((resolve) => {
    const ws = new WebSocket('ws://127.0.0.1:3003/ws/hive', {
      headers: { Authorization: `Bearer ${token}` },
    });
    ws.on('open', () => resolve(ws));
    ws.on('error', () => resolve(null));
  });
}

try {
  await sleep(1000);
  check('no bridge: commands fail', (await post('reset'))[0] === 503);
  check('wrong token refused', (await connect('wrong-token')) === null);

  const bridge = await connect(TOKEN);
  const seen = [];
  bridge.on('message', (m) => {
    const c = JSON.parse(m);
    seen.push(c);
    const state = { windowId: c.body.windowId ?? null, windowState: c.cmd === 'arm-window' ? 'ARMED' : 'WAITING' };
    bridge.send(JSON.stringify({ reply: c.id, state }));
  });
  await sleep(4000); // the game's sniffer retries every 3 s

  const events = [];
  const host = new WebSocket(`ws://127.0.0.1:3011/ws/buzzer`);
  host.on('message', (m) => events.push(JSON.parse(m)));
  let hostClosed = false;
  host.on('close', () => (hostClosed = true));
  await sleep(1000);
  check('host page gets a snapshot', events[0]?.type === 'WINDOW_STATE');

  const open = { windowId: 'p-1', eligibleControllers: ['1', '2'], earlyBuzzPenalty: true };
  let [code, text] = await post('open-window', open);
  check('open-window reaches the bridge', code === 200 && seen.at(-1)?.cmd === 'open-window' &&
    JSON.stringify(seen.at(-1).body) === JSON.stringify(open), text);
  [code, text] = await post('arm-window', { windowId: 'p-1' });
  check('arm-window answers with the state', code === 200 && JSON.parse(text).windowState === 'ARMED', text);
  [code] = await post('led-effect', { effect: 'flash', color: [1, 2, 3] });
  check('light effect forwarded', code === 200 && seen.at(-1).cmd === 'led-effect');
  [code] = await post('open-window', { windowId: 'x' });
  check('bad request refused', code === 400);

  // a burst, as the bridge packs it
  bridge.send(JSON.stringify([
    { judge: { type: 'BUZZ_RECEIVED', payload: { windowId: 'p-1', controllerId: '2' } } },
    { judge: { type: 'BUZZ_ACCEPTED', payload: { windowId: 'p-1', controllerId: '2', elapsedMs: 5 } } },
    { event: 'CLOCK_EXPIRED' },
  ]));
  await sleep(1000);
  check('winner reaches the host page', events.some((e) => e.type === 'BUZZ_ACCEPTED' && e.payload.controllerId === '2' && e.timestamp));
  check('clock expiry reaches the game', expired === 1);

  bridge.close();
  await sleep(1000);
  check('bridge gone: host page told', hostClosed);
  check('bridge gone: commands fail', (await post('reset'))[0] === 503);
} finally {
  relay.kill();
  clock.close();
}
console.log(failed ? `${failed} FAILED` : 'ALL PASS');
process.exit(failed ? 1 : 0);
