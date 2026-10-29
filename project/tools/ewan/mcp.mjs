#!/usr/bin/env node
// EwanEngine の外からの操作の窓口を、MCP の道具として見せる小さなサーバー（stdio・依存なし）。
// リポジトリ直下の .mcp.json から起動される。道具:
//   ewan_call        命令を1つ送って答えを返す（help で一覧）
//   ewan_screenshot  ゲームの最終の絵を撮って、画像として返す（あなたの画面には触らない）
// 窓口そのものの説明は docs/design/remote_console.md
import net from 'node:net';
import fs from 'node:fs';
import readline from 'node:readline';

const PIPE = `\\\\.\\pipe\\${process.env.EWAN_PIPE || 'ewanengine'}`;

function callEngine(cmd, args = {}, timeoutMs = 30000) {
  return new Promise((resolve, reject) => {
    const socket = net.connect(PIPE);
    const id = Date.now() + Math.random();
    let buffer = '';
    const timer = setTimeout(() => { socket.destroy(); reject(new Error(`timed out waiting for '${cmd}'`)); }, timeoutMs);
    socket.once('error', e => { clearTimeout(timer); reject(new Error(`cannot connect to ${PIPE} (is the engine running in Debug/Development?): ${e.message}`)); });
    socket.on('data', chunk => {
      buffer += chunk.toString('utf8');
      let newline;
      while ((newline = buffer.indexOf('\n')) >= 0) {
        const message = JSON.parse(buffer.slice(0, newline));
        buffer = buffer.slice(newline + 1);
        if (message.id !== id) { continue; }
        clearTimeout(timer);
        socket.end();
        if (message.ok) { resolve(message.result); } else { reject(new Error(message.error)); }
      }
    });
    socket.once('connect', () => socket.write(JSON.stringify({ id, cmd, args }) + '\n'));
  });
}

const tools = [
  {
    name: 'ewan_call',
    description: 'Send one command to the running EwanEngine (Debug/Development) and return its JSON result. Use {"cmd":"help"} to list commands (scene.get, entity.get/set/create/destroy, input.press, frame.wait, stats, log.tail, problems, quit ...).',
    inputSchema: {
      type: 'object',
      properties: {
        cmd: { type: 'string', description: 'command name, e.g. entity.get' },
        args: { type: 'object', description: 'command arguments, e.g. {"name":"Box"}' },
        timeoutSeconds: { type: 'number', description: 'how long to wait for the answer (default 30)' },
      },
      required: ['cmd'],
    },
  },
  {
    name: 'ewan_screenshot',
    description: 'Capture the final game image (after post effects, without ImGui; does not touch the user\'s screen) and return it as a PNG image.',
    inputSchema: {
      type: 'object',
      properties: { path: { type: 'string', description: 'where to write the PNG, relative to the game folder (default logs/remote.png)' } },
    },
  },
];

async function runTool(name, input) {
  if (name === 'ewan_call') {
    const result = await callEngine(input.cmd, input.args || {}, (input.timeoutSeconds || 30) * 1000);
    return [{ type: 'text', text: JSON.stringify(result, null, 2) }];
  }
  if (name === 'ewan_screenshot') {
    const result = await callEngine('screenshot', { path: input.path || 'logs/remote.png' });
    const data = fs.readFileSync(result.path).toString('base64');
    return [
      { type: 'text', text: `frame ${result.frame}: ${result.path}` },
      { type: 'image', data, mimeType: 'image/png' },
    ];
  }
  throw new Error(`unknown tool: ${name}`);
}

function send(message) { process.stdout.write(JSON.stringify(message) + '\n'); }

const rl = readline.createInterface({ input: process.stdin });
rl.on('line', async line => {
  line = line.replace(/^﻿/, ''); // PowerShell からパイプで流すと先頭に BOM が付く
  if (!line.trim()) { return; }
  let request;
  try { request = JSON.parse(line); } catch { return; }
  const { id, method, params } = request;
  if (id === undefined) { return; } // 通知（notifications/initialized など）は答えない
  try {
    if (method === 'initialize') {
      send({ jsonrpc: '2.0', id, result: {
        protocolVersion: params?.protocolVersion || '2025-06-18',
        capabilities: { tools: {} },
        serverInfo: { name: 'ewanengine', version: '0.1.0' },
      } });
    } else if (method === 'tools/list') {
      send({ jsonrpc: '2.0', id, result: { tools } });
    } else if (method === 'tools/call') {
      try {
        const content = await runTool(params.name, params.arguments || {});
        send({ jsonrpc: '2.0', id, result: { content } });
      } catch (e) {
        send({ jsonrpc: '2.0', id, result: { content: [{ type: 'text', text: e.message }], isError: true } });
      }
    } else if (method === 'ping') {
      send({ jsonrpc: '2.0', id, result: {} });
    } else {
      send({ jsonrpc: '2.0', id, error: { code: -32601, message: `method not found: ${method}` } });
    }
  } catch (e) {
    send({ jsonrpc: '2.0', id, error: { code: -32603, message: e.message } });
  }
});
