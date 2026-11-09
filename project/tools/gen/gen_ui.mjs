// Sandbox の UI の素材を計算で作る（RGBA の PNG）。使い方: node project/tools/gen/gen_ui.mjs Games/Sandbox/resources/textures
// ui_frame.png: 64x64 の角の丸い白い板（縁は少し濃い）。9 スライスの端は 16 画素（{ left: 16, right: 16, top: 16, bottom: 16 }）。
// 色は Image の color で掛けるので、白で作る。
import fs from 'fs';
import path from 'path';
import zlib from 'zlib';

const out = process.argv[2];

function crc32(buf) {
  let c, crc = 0xffffffff;
  for (let n = 0; n < buf.length; n++) {
    c = (crc ^ buf[n]) & 0xff;
    for (let k = 0; k < 8; k++) { c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; }
    crc = (crc >>> 8) ^ c;
  }
  return (crc ^ 0xffffffff) >>> 0;
}

function chunk(type, data) {
  const length = Buffer.alloc(4); length.writeUInt32BE(data.length);
  const body = Buffer.concat([Buffer.from(type, 'ascii'), data]);
  const crc = Buffer.alloc(4); crc.writeUInt32BE(crc32(body));
  return Buffer.concat([length, body, crc]);
}

function writePng(name, width, height, pixel) {
  const raw = Buffer.alloc((width * 4 + 1) * height);
  for (let y = 0; y < height; y++) {
    raw[y * (width * 4 + 1)] = 0; // 行ごとのフィルタ: なし
    for (let x = 0; x < width; x++) {
      const [r, g, b, a] = pixel(x + 0.5, y + 0.5);
      const o = y * (width * 4 + 1) + 1 + x * 4;
      raw[o] = r; raw[o + 1] = g; raw[o + 2] = b; raw[o + 3] = a;
    }
  }
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0); header.writeUInt32BE(height, 4);
  header[8] = 8; header[9] = 6; header[10] = 0; header[11] = 0; header[12] = 0; // 8bit RGBA
  const png = Buffer.concat([
    Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]),
    chunk('IHDR', header),
    chunk('IDAT', zlib.deflateSync(raw)),
    chunk('IEND', Buffer.alloc(0)),
  ]);
  fs.writeFileSync(path.join(out, name + '.png'), png);
}

// 角の丸い四角までの符号付きの距離（中は負）
function roundedBoxDistance(x, y, w, h, r) {
  const qx = Math.abs(x - w / 2) - (w / 2 - r);
  const qy = Math.abs(y - h / 2) - (h / 2 - r);
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - r;
}

const size = 64, radius = 14, border = 3;
writePng('ui_frame', size, size, (x, y) => {
  const d = roundedBoxDistance(x, y, size, size, radius);
  const alpha = Math.max(0, Math.min(1, 0.5 - d)); // 縁を 1 画素ぼかす
  const shade = d > -border ? 200 : 255;            // 縁は少し濃く
  return [shade, shade, shade, Math.round(alpha * 255)];
});
console.log('wrote ui_frame.png to', out);
