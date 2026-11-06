// Sandbox の音の素材を計算で作る（16bit mono の wav）。使い方: node project/tools/gen/gen_sounds.mjs Games/Sandbox/resources/sounds
import fs from 'fs';
import path from 'path';
const out = process.argv[2];
const rate = 22050;
function write(name, samples) {
  const data = Buffer.alloc(samples.length * 2);
  samples.forEach((s, i) => data.writeInt16LE(Math.round(Math.max(-1, Math.min(1, s)) * 32767), i * 2));
  const h = Buffer.alloc(44);
  h.write('RIFF', 0); h.writeUInt32LE(36 + data.length, 4); h.write('WAVE', 8); h.write('fmt ', 12);
  h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(rate, 24);
  h.writeUInt32LE(rate * 2, 28); h.writeUInt16LE(2, 32); h.writeUInt16LE(16, 34); h.write('data', 36); h.writeUInt32LE(data.length, 40);
  fs.writeFileSync(path.join(out, name + '.wav'), Buffer.concat([h, data]));
}
function make(seconds, fn) {
  const n = Math.floor(seconds * rate), a = new Array(n);
  for (let i = 0; i < n; i++) a[i] = fn(i / rate, i / n);
  return a;
}
let seed = 12345;
const noise = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 2147483648 - 1; };
const tau = Math.PI * 2;
// 炎の音など、低く濾した雑音
function lowNoise(amount) { let y = 0; return () => (y += (noise() - y) * amount); }

// 撃つ: 高い音から急に下がる
{ let ph = 0; write('shot', make(0.16, (t, r) => { ph += tau * (1400 - 1150 * Math.sqrt(r)) / rate; return (Math.sin(ph) * 0.5 + noise() * 0.18 * (1 - r)) * Math.pow(1 - r, 2) * 0.9; })); }
// 当たる: 低い衝撃と雑音
{ const n = lowNoise(0.5); write('hit', make(0.22, (t, r) => (Math.sin(tau * (150 - 90 * r) * t) * 0.7 + n() * 0.9) * Math.pow(1 - r, 3))); }
// コイン: 2つの音が続く
write('coin', make(0.34, t => { const f = t < 0.08 ? 988 : 1319; const e = t < 0.08 ? 1 - t * 2 : Math.pow(1 - (t - 0.08) / 0.26, 2); return (Math.sign(Math.sin(tau * f * t)) * 0.18 + Math.sin(tau * f * t) * 0.3) * e; }));
// 跳ぶ: 上がる音
{ let ph = 0; write('jump', make(0.16, (t, r) => { ph += tau * (260 + 480 * r) / rate; return Math.sin(ph) * 0.5 * (1 - r); })); }
// 着地: 低くて短い
{ const n = lowNoise(0.25); write('land', make(0.14, (t, r) => (Math.sin(tau * 90 * t) * 0.8 + n() * 0.7) * Math.pow(1 - r, 2))); }
// たき火: 繰り返す低い雑音（頭と尻を混ぜてつなぎ目を消す）とパチパチ
{
  const n = lowNoise(0.06), len = Math.floor(2.0 * rate), base = make(2.0, () => n() * 1.6 + 0), fade = Math.floor(0.2 * rate);
  const a = base.slice(0, len - fade);
  for (let i = 0; i < fade; i++) { const k = i / fade; a[i] = base[i] * k + base[len - fade + i] * (1 - k); }
  for (let c = 0; c < 14; c++) { const p = Math.floor(Math.abs(noise()) * (a.length - 400)); const v = 0.25 + Math.abs(noise()) * 0.45; for (let i = 0; i < 300; i++) { a[p + i] += noise() * v * Math.pow(1 - i / 300, 4); } }
  write('fire_loop', a);
}
// BGM: 4 小節の和音とベースを繰り返す（8 秒。頭と尻がつながる）
{
  const chords = [[220, 261.63, 329.63], [174.61, 220, 261.63], [130.81, 196, 261.63], [196, 246.94, 293.66]];
  const bar = 2.0;
  write('bgm_sandbox', make(8.0, t => {
    const i = Math.floor(t / bar) % 4, local = t - i * bar, c = chords[i];
    const env = Math.min(local / 0.15, 1) * Math.min((bar - local) / 0.15, 1);
    let s = 0;
    for (const f of c) { s += (Math.sin(tau * f * t) + 0.3 * Math.sin(tau * f * 2.003 * t)) * 0.11; }
    const beat = (t % 0.5) / 0.5;
    s += Math.sin(tau * (c[0] / 2) * t) * 0.22 * Math.pow(1 - beat, 2);
    const eighth = Math.floor(t / 0.25) % 8, arp = c[eighth % 3] * 2, e8 = (t % 0.25) / 0.25;
    s += Math.sin(tau * arp * t) * 0.07 * Math.pow(1 - e8, 3);
    return s * env;
  }));
}
console.log(fs.readdirSync(out).join(' '));
