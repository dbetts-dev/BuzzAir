// A pretend BuzzAir for practice: our real relay on its own ports with its
// own throwaway password, and a stand-in for the Bridge running the game's
// own judge. It never touches the real relay (3002/3003) or the real Bridge.
//   press controller 12: curl -X POST http://127.0.0.1:3012/api/buzzer/simulate/12
import { spawn } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import { dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import WebSocket from 'ws';

const here = dirname(fileURLToPath(import.meta.url));
const token = randomBytes(16).toString('hex');
const { JudgeController } = await import(
  pathToFileURL(join(here, '../../server/dist/shared/buzzer/judgeController.js')));

const relay = spawn(process.execPath, ['relay.mjs'], {
  cwd: join(here, '../relay'),
  env: {
    PATH: process.env.PATH, HIVE_TOKEN: token,
    HUB_HOST: '127.0.0.1', HUB_PORT: '3013', PI_HOST: '127.0.0.1', PI_PORT: '3012',
  },
  stdio: 'inherit',
});
relay.on('exit', () => process.exit(1));
for (const s of ['SIGINT', 'SIGTERM']) process.on(s, () => (relay.kill(), process.exit(0)));

const judge = new JudgeController();
let ws;
const up = (o) => ws.readyState === WebSocket.OPEN && ws.send(JSON.stringify(o));
judge.onEvent(({ type, payload }) => up({ judge: { type, payload } }));
const act = {
  'open-window': (b) => judge.openWindow(b),
  'arm-window': (b) => judge.armWindow(b.windowId),
  'close-window': (b) => judge.closeWindow(b.windowId),
  reset: () => judge.reset(),
  simulate: (b) => judge.receiveBuzz(b.controllerId),
};
function connect() {
  ws = new WebSocket('ws://127.0.0.1:3013/ws/hive', { headers: { Authorization: `Bearer ${token}` } });
  ws.on('message', (m) => {
    const { cmd, id, body } = JSON.parse(m);
    act[cmd]?.(body ?? {});
    up({ reply: id, state: judge.getWindowState() });
  });
  ws.on('error', () => {});
  ws.on('close', () => setTimeout(connect, 500));
}
connect();
