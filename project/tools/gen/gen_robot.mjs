// Sandbox の試験用の人形（骨つきの glb）を計算で作る。使い方: node project/tools/gen/gen_robot.mjs Games/Sandbox/resources/Robot/Robot.glb
// 箱を骨に1つずつ付けただけの形。クリップは Idle・Run・Wave・Slash1〜3・Hit。ボーンは hips > chest > head / arm_l > hand_l / arm_r > hand_r、hips > leg_l > foot_l / leg_r > foot_r
import fs from 'fs';
const out = process.argv[2];

// 骨（親から順）。pos は親からのずれ
const joints = [
  { name: 'hips', parent: -1, pos: [0, 1.0, 0] },
  { name: 'chest', parent: 0, pos: [0, 0.15, 0] },
  { name: 'head', parent: 1, pos: [0, 0.65, 0] },
  { name: 'arm_l', parent: 1, pos: [0.38, 0.55, 0] },
  { name: 'hand_l', parent: 3, pos: [0, -0.6, 0] },
  { name: 'arm_r', parent: 1, pos: [-0.38, 0.55, 0] },
  { name: 'hand_r', parent: 5, pos: [0, -0.6, 0] },
  { name: 'leg_l', parent: 0, pos: [0.16, -0.05, 0] },
  { name: 'foot_l', parent: 7, pos: [0, -0.9, 0] },
  { name: 'leg_r', parent: 0, pos: [-0.16, -0.05, 0] },
  { name: 'foot_r', parent: 9, pos: [0, -0.9, 0] },
];
joints.forEach((j, i) => { const p = j.parent < 0 ? [0, 0, 0] : joints[j.parent].world; j.world = [p[0] + j.pos[0], p[1] + j.pos[1], p[2] + j.pos[2]]; j.index = i; });

// 箱（骨の番号・中心のワールド・大きさ）
const boxes = [
  [0, [0, 0.98, 0], [0.5, 0.26, 0.3]],
  [1, [0, 1.45, 0], [0.62, 0.62, 0.34]],
  [2, [0, 1.98, 0], [0.34, 0.34, 0.34]],
  [3, [0.38, 1.4, 0], [0.16, 0.6, 0.16]],
  [5, [-0.38, 1.4, 0], [0.16, 0.6, 0.16]],
  [4, [0.38, 1.03, 0], [0.18, 0.14, 0.18]],
  [6, [-0.38, 1.03, 0], [0.18, 0.14, 0.18]],
  [7, [0.16, 0.5, 0], [0.2, 0.88, 0.2]],
  [9, [-0.16, 0.5, 0], [0.2, 0.88, 0.2]],
  [8, [0.16, 0.05, 0.06], [0.22, 0.1, 0.34]],
  [10, [-0.16, 0.05, 0.06], [0.22, 0.1, 0.34]],
];
const pos = [], nor = [], uv = [], jnt = [], wgt = [], idx = [];
const faces = [[[1, 0, 0], [0, 1, 0], [0, 0, 1]], [[-1, 0, 0], [0, 1, 0], [0, 0, -1]], [[0, 1, 0], [0, 0, 1], [1, 0, 0]], [[0, -1, 0], [0, 0, -1], [1, 0, 0]], [[0, 0, 1], [1, 0, 0], [0, 1, 0]], [[0, 0, -1], [-1, 0, 0], [0, 1, 0]]];
for (const [bone, c, s] of boxes) {
  for (const [n, u, v] of faces) {
    const base = pos.length / 3;
    for (const [a, b] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) {
      for (let k = 0; k < 3; k++) { pos.push(c[k] + (n[k] + u[k] * a + v[k] * b) * s[k] / 2); nor.push(n[k]); }
      uv.push((a + 1) / 2, (b + 1) / 2);
      jnt.push(bone, 0, 0, 0); wgt.push(1, 0, 0, 0);
    }
    idx.push(base, base + 1, base + 2, base, base + 2, base + 3);
  }
}
// 外から見て反時計回りになるように、面の向きを直す（u × v が n と逆の面は順番を入れ替える）
for (let f = 0; f < idx.length; f += 3) {
  const P = (i) => [pos[idx[i] * 3], pos[idx[i] * 3 + 1], pos[idx[i] * 3 + 2]], N = [nor[idx[f] * 3], nor[idx[f] * 3 + 1], nor[idx[f] * 3 + 2]];
  const a = P(f), b = P(f + 1), c = P(f + 2), e1 = [0, 1, 2].map((k) => b[k] - a[k]), e2 = [0, 1, 2].map((k) => c[k] - a[k]);
  const cross = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
  if (cross[0] * N[0] + cross[1] * N[1] + cross[2] * N[2] < 0) { const t = idx[f + 1]; idx[f + 1] = idx[f + 2]; idx[f + 2] = t; }
}

// クリップ: 骨の名前 → (t) => [軸の角度（度）の x, z]
const qx = (deg) => { const r = deg * Math.PI / 360; return [Math.sin(r), 0, 0, Math.cos(r)]; };
const qz = (deg) => { const r = deg * Math.PI / 360; return [0, 0, Math.sin(r), Math.cos(r)]; };
const sin = (t, p = 0) => Math.sin(2 * Math.PI * t + p);
// 振り抜く動き: at までは振りかぶり、その先で速く進む（0〜1）
const swing = (t, at = 0.3) => { const x = Math.min(Math.max((t - at) / 0.25, 0), 1); return x * x * (3 - 2 * x); };
const mulq = (a, b) => [a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]];
// 全部の骨の回転を、1つの関数（t → 骨ごとの回転）から作る（書いていない骨はまっすぐ）
const POSE_BONES = ['chest', 'head', 'arm_l', 'hand_l', 'arm_r', 'hand_r', 'leg_l', 'foot_l', 'leg_r', 'foot_r'];
const pose = (fn) => Object.fromEntries(POSE_BONES.map((bone) => [bone, (t) => fn(t)[bone] ?? [0, 0, 0, 1]]));

const clips = {
  Idle: { seconds: 1.6, rot: { chest: (t) => qx(2 * sin(t)), head: (t) => qx(-2 * sin(t)), arm_l: (t) => qz(6 + 2 * sin(t)), arm_r: (t) => qz(-6 - 2 * sin(t)), hand_l: () => qx(-8), hand_r: () => qx(-8), leg_l: () => qx(0), leg_r: () => qx(0), foot_l: () => qx(0), foot_r: () => qx(0) }, hips: (t) => [0, 1.0 + 0.012 * sin(t), 0] },
  Run: { seconds: 0.6, rot: { chest: (t) => qx(10), head: (t) => qx(-6), arm_l: (t) => qx(45 * sin(t)), arm_r: (t) => qx(-45 * sin(t)), hand_l: () => qx(-50), hand_r: () => qx(-50), leg_l: (t) => qx(-45 * sin(t)), leg_r: (t) => qx(45 * sin(t)), foot_l: (t) => qx(35 + 35 * sin(t, Math.PI / 2)), foot_r: (t) => qx(35 - 35 * sin(t, Math.PI / 2)) }, hips: (t) => [0, 1.02 + 0.05 * Math.abs(sin(t)), 0] },
  // 3段攻撃。右手（arm_r）を振る。頭の方で振りかぶって、途中から速く振り抜く
  Slash1: { seconds: 0.5, rot: pose((t) => ({ chest: qx(5 + 12 * swing(t)), arm_r: qx(-140 + 110 * swing(t)), hand_r: qx(-20), arm_l: qz(10), leg_l: qx(-15), leg_r: qx(15), foot_l: qx(15), foot_r: qx(10) })), hips: () => [0, 0.96, 0] },
  Slash2: { seconds: 0.5, rot: pose((t) => ({ chest: qz(-14 + 28 * swing(t)), arm_r: mulq(qz(-90), qx(-40 + 80 * swing(t))), hand_r: qx(-10), arm_l: qz(14), leg_l: qx(15), leg_r: qx(-15), foot_l: qx(10), foot_r: qx(15) })), hips: () => [0, 0.96, 0] },
  Slash3: { seconds: 0.75, rot: pose((t) => ({ chest: qx(-10 + 35 * swing(t, 0.45)), arm_r: qx(-175 + 150 * swing(t, 0.45)), arm_l: qx(-175 + 150 * swing(t, 0.45)), hand_r: qx(-15), hand_l: qx(-15), leg_l: qx(-30), leg_r: qx(25), foot_l: qx(25), foot_r: qx(15) })), hips: (t) => [0, 1.0 - 0.14 * swing(t, 0.45), 0] },
  // 当てられたとき（のけぞって戻る）
  Hit: { seconds: 0.4, rot: pose((t) => { const k = Math.sin(Math.PI * Math.min(t * 1.4, 1)); return { chest: qx(-22 * k), head: qx(-14 * k), arm_l: qz(30 * k), arm_r: qz(-30 * k) }; }), hips: () => [0, 1.0, 0] },
  // 上半身レイヤー用（chest から先だけ）
  Wave: { seconds: 0.8, rot: { chest: () => qx(-4), head: (t) => qz(6 * sin(t)), arm_l: () => qz(8), hand_l: () => qx(-10), arm_r: (t) => qz(-150 - 18 * sin(t)), hand_r: (t) => qz(15 * sin(t, 1)) } },
};

// バイナリを組む
const chunks = [], bufferViews = [], accessors = [];
let offset = 0;
function push(buf, target, type, componentType, count, extra = {}) {
  const pad = (4 - (offset % 4)) % 4; if (pad) { chunks.push(Buffer.alloc(pad)); offset += pad; }
  bufferViews.push({ buffer: 0, byteOffset: offset, byteLength: buf.length, ...(target ? { target } : {}) });
  chunks.push(buf); offset += buf.length;
  accessors.push({ bufferView: bufferViews.length - 1, componentType, count, type, ...extra });
  return accessors.length - 1;
}
const f32 = (a) => { const b = Buffer.alloc(a.length * 4); a.forEach((v, i) => b.writeFloatLE(v, i * 4)); return b; };
const u16 = (a) => { const b = Buffer.alloc(a.length * 2); a.forEach((v, i) => b.writeUInt16LE(v, i * 2)); return b; };
const u8 = (a) => Buffer.from(a);
const minmax = (a) => { const mi = [1e9, 1e9, 1e9], ma = [-1e9, -1e9, -1e9]; for (let i = 0; i < a.length; i += 3) { for (let k = 0; k < 3; k++) { mi[k] = Math.min(mi[k], a[i + k]); ma[k] = Math.max(ma[k], a[i + k]); } } return { min: mi, max: ma }; };
const aPos = push(f32(pos), 34962, 'VEC3', 5126, pos.length / 3, minmax(pos));
const aNor = push(f32(nor), 34962, 'VEC3', 5126, nor.length / 3);
const aUv = push(f32(uv), 34962, 'VEC2', 5126, uv.length / 2);
const aJnt = push(u8(jnt), 34962, 'VEC4', 5121, jnt.length / 4);
const aWgt = push(f32(wgt), 34962, 'VEC4', 5126, wgt.length / 4);
const aIdx = push(u16(idx), 34963, 'SCALAR', 5123, idx.length);
const ibm = [];
for (const j of joints) { ibm.push(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -j.world[0], -j.world[1], -j.world[2], 1); }
const aIbm = push(f32(ibm), null, 'MAT4', 5126, joints.length);

const animations = [];
for (const [name, clip] of Object.entries(clips)) {
  const samplers = [], channels = [];
  const steps = 24;
  const times = []; for (let i = 0; i <= steps; i++) { times.push(clip.seconds * i / steps); }
  const aTime = push(f32(times), null, 'SCALAR', 5126, times.length, { min: [0], max: [clip.seconds] });
  for (const [bone, fn] of Object.entries(clip.rot)) {
    const v = []; for (let i = 0; i <= steps; i++) { v.push(...fn(i / steps)); }
    samplers.push({ input: aTime, output: push(f32(v), null, 'VEC4', 5126, times.length), interpolation: 'LINEAR' });
    channels.push({ sampler: samplers.length - 1, target: { node: joints.findIndex((j) => j.name === bone), path: 'rotation' } });
  }
  if (clip.hips) {
    const v = []; for (let i = 0; i <= steps; i++) { v.push(...clip.hips(i / steps)); }
    samplers.push({ input: aTime, output: push(f32(v), null, 'VEC3', 5126, times.length), interpolation: 'LINEAR' });
    channels.push({ sampler: samplers.length - 1, target: { node: 0, path: 'translation' } });
  }
  animations.push({ name, samplers, channels });
}

const nodes = joints.map((j, i) => ({ name: j.name, translation: j.pos, children: joints.filter((c) => c.parent === i).map((c) => c.index) }));
nodes.forEach((n) => { if (!n.children.length) { delete n.children; } });
nodes.push({ name: 'Robot', mesh: 0, skin: 0 });
const gltf = {
  asset: { version: '2.0', generator: 'gen_robot.mjs' },
  scene: 0, scenes: [{ nodes: [0, joints.length] }], nodes,
  meshes: [{ name: 'Robot', primitives: [{ attributes: { POSITION: aPos, NORMAL: aNor, TEXCOORD_0: aUv, JOINTS_0: aJnt, WEIGHTS_0: aWgt }, indices: aIdx, material: 0 }] }],
  materials: [{ name: 'Body', pbrMetallicRoughness: { baseColorFactor: [0.75, 0.42, 0.2, 1], metallicFactor: 0.1, roughnessFactor: 0.55 } }],
  skins: [{ inverseBindMatrices: aIbm, joints: joints.map((j) => j.index), skeleton: 0 }],
  animations, accessors, bufferViews, buffers: [{ byteLength: 0 }],
};
const bin = Buffer.concat(chunks); const binPad = (4 - (bin.length % 4)) % 4; const binAll = Buffer.concat([bin, Buffer.alloc(binPad)]);
gltf.buffers[0].byteLength = binAll.length;
let jsonText = JSON.stringify(gltf); while (Buffer.byteLength(jsonText) % 4) { jsonText += ' '; }
const jsonBuf = Buffer.from(jsonText);
const head = Buffer.alloc(12); head.writeUInt32LE(0x46546C67, 0); head.writeUInt32LE(2, 4); head.writeUInt32LE(12 + 8 + jsonBuf.length + 8 + binAll.length, 8);
const c1 = Buffer.alloc(8); c1.writeUInt32LE(jsonBuf.length, 0); c1.writeUInt32LE(0x4E4F534A, 4);
const c2 = Buffer.alloc(8); c2.writeUInt32LE(binAll.length, 0); c2.writeUInt32LE(0x004E4942, 4);
fs.writeFileSync(out, Buffer.concat([head, c1, jsonBuf, c2, binAll]));
console.log('wrote', out, binAll.length, 'bytes', joints.length, 'joints', pos.length / 3, 'vertices');
