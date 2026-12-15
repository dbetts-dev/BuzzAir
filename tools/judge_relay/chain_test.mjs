// The whole chain with a real bridge: game server -> relay -> bridge,
// compared with a game server judging by itself.
//   REF 127.0.0.1:3001  no JUDGE_URL
//   NEW 127.0.0.1:3011  JUDGE_URL = the relay; the bridge dials the relay
//   node chain_test.mjs [commands] [seed]
//   REF=host:port NEW=host:port to aim it elsewhere (e.g. NEW = the VPS game)
import WebSocket from 'ws';

const REF = process.env.REF ?? '127.0.0.1:3001';
const NEW = process.env.NEW ?? '127.0.0.1:3011';
const ROUNDS = Number(process.argv[2] ?? 300);
let seed = Number(process.argv[3] ?? 1);
const rand = (n) => (seed = (seed * 48271) % 2147483647) % n;
const pick = (a) => a[rand(a.length)];
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const ids = ['1', '2', '3', '4', '5', '6'];

function listen(host) {
  return new Promise((resolve, reject) => {
    const got = [];
    const ws = new WebSocket(`ws://${host}/ws/buzzer`);
    ws.on('message', (m) => {
      const { type, payload } = JSON.parse(m);
      const p = { ...payload };
      delete p.elapsedMs;
      got.push(`${type} ${JSON.stringify(p, Object.keys(p).sort())}`);
    });
    ws.on('open', () => resolve({ ws, got }));
    ws.on('error', reject);
  });
}

async function post(host, path, body) {
  const r = await fetch(`http://${host}/api/buzzer/${path}`, {
    method: 'POST',
    headers: body ? { 'Content-Type': 'application/json' } : {},
    body: body ? JSON.stringify(body) : undefined,
  });
  return `${r.status} ${await r.text()}`;
}

function step() {
  const windowId = pick(['p-a', 'p-b']);
  const kind = pick(['open', 'arm', 'arm', 'buzz', 'buzz', 'buzz', 'buzz', 'close', 'reset', 'legacy']);
  if (kind === 'open') {
    const eligibleControllers = rand(3) ? ids.filter(() => rand(2)) : [];
    return ['open-window', { windowId, eligibleControllers, earlyBuzzPenalty: !!rand(2), ...(rand(3) ? {} : { isSteal: true }) }];
  }
  if (kind === 'arm') return ['arm-window', { windowId }];
  if (kind === 'close') return ['close-window', { windowId }];
  if (kind === 'reset') return ['reset'];
  if (kind === 'legacy') return ['arm'];
  return [`simulate/${pick(ids)}`];
}

await post(REF, 'reset');
await post(NEW, 'reset');
await sleep(500);
const ref = await listen(REF);
const chain = await listen(NEW);
await sleep(300);
ref.got.length = chain.got.length = 0; // the two snapshots
let replies = 0;
const times = [];
for (let i = 0; i < ROUNDS; i++) {
  const [path, body] = step();
  const a = await post(REF, path, body);
  const t = performance.now();
  const b = await post(NEW, path, body);
  times.push(performance.now() - t);
  if (a !== b && replies++ < 5) console.log('reply differs', path, '|', a, '|', b);
}
await sleep(1500);
let at = ref.got.findIndex((e, i) => e !== chain.got[i]);
if (at < 0 && ref.got.length !== chain.got.length) at = ref.got.length;
if (at >= 0) console.log(`first difference at event ${at}:\n  ref   ${ref.got[at]}\n  chain ${chain.got[at]}`);
times.sort((x, y) => x - y);
console.log(`${ROUNDS} commands: ${ref.got.length} events from the reference, ${chain.got.length} through the chain, ${replies} replies differ`);
console.log(`command round trip: median ${times[times.length >> 1].toFixed(0)} ms, worst ${times.at(-1).toFixed(0)} ms`);
console.log(at < 0 && !replies ? 'PASS' : 'FAIL');
await post(NEW, 'reset');
ref.ws.close();
chain.ws.close();
