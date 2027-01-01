// Is the Bridge's judge the same as Brian's? Builds src/hive_bridge/judge.cpp
// for this computer, sends both the same random commands and presses, and
// compares every event, field by field. No board needed (parity_board.py
// does the same with one). Needs g++, and any Bridge build
// (`pio run -e hive_bridge_c3`) done once, for ArduinoJson.
//   GAME=<game-show checkout, server built>  node parity_test.mjs [commands] [seed]
import { execFileSync, spawn } from 'node:child_process';
import { existsSync, mkdtempSync, readdirSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { createInterface } from 'node:readline';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '../..');
const libs = join(root, '.pio/libdeps');
const JSON_LIB = process.env.ARDUINOJSON ?? readdirSync(libs).map((e) => join(libs, e, 'ArduinoJson/src')).find(existsSync);
const { JudgeController } = await import(pathToFileURL(join(process.env.GAME, 'server/dist/shared/buzzer/judgeController.js')));
const COUNT = Number(process.argv[2] ?? 20000);
let seed = Number(process.argv[3] ?? 1);
const rand = (n) => (seed = (seed * 48271) % 2147483647) % n;
const pick = (a) => a[rand(a.length)];
const ids = ['1', '2', '3', '4', '5', '6'];

const dir = mkdtempSync(join(tmpdir(), 'judge-'));
const exe = join(dir, 'judge');
execFileSync('g++', ['-std=c++17', '-O1', `-I${join(here, 'judge_host')}`, `-I${join(root, 'src/hive_bridge')}`, `-I${JSON_LIB}`,
  join(here, 'judge_host/main.cpp'), join(root, 'src/hive_bridge/judge.cpp'), '-o', exe], { stdio: 'inherit' });
const board = spawn(exe, { stdio: ['pipe', 'pipe', 'inherit'] });
const lines = createInterface({ input: board.stdout })[Symbol.asyncIterator]();

function step() {
  const windowId = rand(8) ? 'p-a' : 'p-b';
  const kind = pick(['open', 'arm', 'buzz', 'buzz', 'buzz', 'buzz', 'buzz', 'buzz', 'close', 'reset', 'arm-legacy']);
  if (kind === 'open') {
    const eligibleControllers = rand(3) ? ids.filter(() => !rand(3)) : [];
    return ['open-window', { windowId, eligibleControllers, earlyBuzzPenalty: !!rand(3), ...(rand(3) ? {} : { isSteal: true }) }];
  }
  if (kind === 'arm') return ['arm-window', { windowId }];
  if (kind === 'close') return ['close-window', { windowId }];
  if (kind === 'reset') return ['reset', {}];
  if (kind === 'arm-legacy') return ['arm', {}];
  return ['simulate', { controllerId: pick(ids) }];
}

const judge = new JudgeController();
let events = [];
// Through JSON and back, as on the wire; the time since arming differs.
const plain = ({ type, payload }) => {
  const p = JSON.parse(JSON.stringify(payload ?? {}));
  delete p.elapsedMs;
  return `${type} ${JSON.stringify(p, Object.keys(p).sort())}`;
};
judge.onEvent((e) => events.push(plain(e)));
const apply = {
  'open-window': (b) => judge.openWindow(structuredClone(b)),
  'arm-window': (b) => judge.armWindow(b.windowId),
  'close-window': (b) => judge.closeWindow(b.windowId),
  reset: () => judge.reset(),
  arm: () => (judge.openWindow({ windowId: 'legacy-arm', eligibleControllers: [], earlyBuzzPenalty: false }), judge.armWindow('legacy-arm')),
  simulate: (b) => judge.receiveBuzz(b.controllerId),
};

const { log, warn } = console;
const seen = {};
let bad = null, total = 0;
for (let i = 0; i < COUNT && !bad; i++) {
  const [cmd, body] = step();
  events = [];
  console.log = console.warn = () => {}; // his judge logs each step
  apply[cmd](body);
  Object.assign(console, { log, warn });
  const want = [...events, JSON.stringify(judge.getWindowState())];
  board.stdin.write(`${JSON.stringify({ cmd, body })}\n`);
  const got = [];
  for (;;) {
    const e = JSON.parse((await lines.next()).value);
    if (e.state) { got.push(JSON.stringify(e.state)); break; }
    got.push(plain(e));
  }
  for (const e of events) { const t = e.split(' ')[0]; seen[t] = (seen[t] ?? 0) + 1; total++; }
  if (want.join('\n') !== got.join('\n')) bad = { i, cmd, body, want, got };
}
board.kill();
rmSync(dir, { recursive: true, force: true });
if (bad) log('first difference:', JSON.stringify(bad, null, 1));
log(`${COUNT} commands, ${total} events: ${JSON.stringify(seen)}`);
log(bad ? 'FAIL' : 'PASS');
process.exit(bad ? 1 : 0);
