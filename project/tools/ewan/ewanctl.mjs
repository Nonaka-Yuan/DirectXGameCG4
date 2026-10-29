#!/usr/bin/env node
// 動いている EwanEngine に、外からの操作の窓口（名前付きパイプ）で命令を1つ送って、答えを表示する。
//
//   node tools/ewan/ewanctl.mjs help
//   node tools/ewan/ewanctl.mjs entity.get '{"name":"Box"}'
//   node tools/ewan/ewanctl.mjs input.press '{"action":"Jump","frames":1}'
//   node tools/ewan/ewanctl.mjs screenshot '{"path":"logs/remote.png"}'
//
// --pipe NAME    パイプ名（既定 ewanengine。エンジンを -pipe NAME で起動したとき）
// --wait SEC     つながるまで待つ秒数（エンジンを起動した直後に使う。既定 0）
// --timeout SEC  答えを待つ秒数（既定 30。frame.wait などは長めに）
// 終了コード: 0 = ok、1 = エンジンがエラーを返した、2 = つながらない・時間切れ
import net from 'node:net';

const argv = process.argv.slice(2);
const option = (name, fallback) => {
  const i = argv.indexOf(name);
  if (i < 0) { return fallback; }
  const value = argv[i + 1];
  argv.splice(i, 2);
  return value;
};
const pipeName = option('--pipe', 'ewanengine');
const waitSeconds = Number(option('--wait', '0'));
const timeoutSeconds = Number(option('--timeout', '30'));
const [cmd, argsText] = argv;
if (!cmd) {
  console.error('usage: ewanctl <command> [json-args] [--pipe NAME] [--wait SEC] [--timeout SEC]');
  process.exit(2);
}

let args = {};
if (argsText) {
  try { args = JSON.parse(argsText); } catch (e) { console.error(`args is not JSON: ${e.message}`); process.exit(2); }
}

const path = `\\\\.\\pipe\\${pipeName}`;
const deadline = Date.now() + waitSeconds * 1000;

function connect() {
  return new Promise((resolve, reject) => {
    const socket = net.connect(path);
    socket.once('connect', () => resolve(socket));
    socket.once('error', reject);
  });
}

async function connectWithRetry() {
  for (;;) {
    try { return await connect(); } catch (e) {
      if (Date.now() >= deadline) { throw e; }
      await new Promise(r => setTimeout(r, 250));
    }
  }
}

try {
  const socket = await connectWithRetry();
  const id = Date.now();
  let buffer = '';
  const timer = setTimeout(() => { console.error(`timed out waiting for '${cmd}'`); process.exit(2); }, timeoutSeconds * 1000);
  socket.on('data', chunk => {
    buffer += chunk.toString('utf8');
    let newline;
    while ((newline = buffer.indexOf('\n')) >= 0) {
      const line = buffer.slice(0, newline);
      buffer = buffer.slice(newline + 1);
      const message = JSON.parse(line);
      if (message.id !== id) { continue; }
      clearTimeout(timer);
      if (message.ok) {
        console.log(JSON.stringify(message.result, null, 2));
        socket.end();
        process.exit(0);
      }
      console.error(`error: ${message.error}`);
      socket.end();
      process.exit(1);
    }
  });
  socket.write(JSON.stringify({ id, cmd, args }) + '\n');
} catch (e) {
  console.error(`cannot connect to ${path} (is the engine running in Debug/Development?): ${e.message}`);
  process.exit(2);
}
