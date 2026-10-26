// ステージの見た目（ブロックと空）を作るスクリプト。テーマは「夜の機械都市」。
//
//   node Convoy/tools/generate_environment.js
//
// 作るもの（Convoy/resources/ の下）:
//   block/block.obj, block.mtl   ブロックの箱（面ごとに絵が正立するUV）
//   block/block.dds              ブロックの絵（鋼の板。縁の面取り・リベット・はめ込みの溝）
//   block/block_top.dds          上が空いているブロックの絵（上の縁にシアンの光る線。足場の目印）
//   skybox/night_city.dds        空（紺の夜空・星・月・遠くのビル街の明かり）
//   skybox/boss_alert.dds        ボス部屋の空（同じ街を赤く染めた警戒色）
//
// DDS は R8G8B8A8_UNORM で書く。エンジンは DDS を色空間の変換なしで読むので、ここで決めた色がそのまま画面に出る
// （PNG は sRGB 扱いで暗く出る）。
const fs = require("fs");
const path = require("path");

const resources = path.join(__dirname, "..", "resources");

// ---------------------------------------------------------------- 共通
function clamp01(v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
function mix(a, b, t) { return [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t]; }
function smooth(e0, e1, x) { const t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

/// 整数の組から 0〜1 の疑似乱数（同じ入力なら毎回同じ）
function hash(...n) {
	let h = 2166136261;
	for (const v of n) {
		h ^= (v | 0) + 0x9e3779b9;
		h = Math.imul(h ^ (h >>> 15), 0x85ebca6b);
		h = Math.imul(h ^ (h >>> 13), 0xc2b2ae35);
		h ^= h >>> 16;
	}
	return (h >>> 0) / 4294967296;
}

/// なめらかな値ノイズ（0〜1）
function valueNoise(x, y, seed) {
	const xi = Math.floor(x), yi = Math.floor(y);
	const xf = x - xi, yf = y - yi;
	const u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf);
	const a = hash(xi, yi, seed), b = hash(xi + 1, yi, seed), c = hash(xi, yi + 1, seed), d = hash(xi + 1, yi + 1, seed);
	return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
function fbm(x, y, seed, octaves) {
	let sum = 0, amp = 0.5, total = 0;
	for (let i = 0; i < octaves; i++) {
		sum += valueNoise(x, y, seed + i * 17) * amp;
		total += amp;
		x *= 2; y *= 2; amp *= 0.5;
	}
	return sum / total;
}

/// DDS（R8G8B8A8_UNORM、ミップマップなし）。faces が6枚ならキューブマップ
function writeDds(file, size, faces) {
	const header = Buffer.alloc(128);
	header.write("DDS ", 0, "ascii");
	header.writeUInt32LE(124, 4);                 // dwSize
	header.writeUInt32LE(0x1 | 0x2 | 0x4 | 0x8 | 0x1000, 8); // CAPS | HEIGHT | WIDTH | PITCH | PIXELFORMAT
	header.writeUInt32LE(size, 12);               // height
	header.writeUInt32LE(size, 16);               // width
	header.writeUInt32LE(size * 4, 20);           // pitch
	header.writeUInt32LE(32, 76);                 // ddspf.dwSize
	header.writeUInt32LE(0x40 | 0x1, 80);         // RGB | ALPHAPIXELS
	header.writeUInt32LE(32, 88);                 // bit count
	header.writeUInt32LE(0x000000ff, 92);         // R
	header.writeUInt32LE(0x0000ff00, 96);         // G
	header.writeUInt32LE(0x00ff0000, 100);        // B
	header.writeUInt32LE(0xff000000, 104);        // A
	const isCube = faces.length === 6;
	header.writeUInt32LE(0x1000 | (isCube ? 0x8 : 0), 108); // TEXTURE | COMPLEX
	header.writeUInt32LE(isCube ? 0xfe00 : 0, 112);         // CUBEMAP | 全6面
	fs.mkdirSync(path.dirname(file), { recursive: true });
	fs.writeFileSync(file, Buffer.concat([header, ...faces]));
	console.log("wrote", path.relative(resources, file), (fs.statSync(file).size / 1024 / 1024).toFixed(1) + "MB");
}

function render(size, shade) {
	const buffer = Buffer.alloc(size * size * 4);
	for (let y = 0; y < size; y++) {
		for (let x = 0; x < size; x++) {
			const c = shade(x, y);
			const i = (y * size + x) * 4;
			buffer[i] = Math.round(clamp01(c[0]) * 255);
			buffer[i + 1] = Math.round(clamp01(c[1]) * 255);
			buffer[i + 2] = Math.round(clamp01(c[2]) * 255);
			buffer[i + 3] = 255;
		}
	}
	return buffer;
}

// ---------------------------------------------------------------- ブロック
// 画面ではライト（ハーフランバート）で 0.6〜0.8 倍ほどに暗くなるので、絵は少し明るめに作る
const BLOCK = {
	size: 256,
	outline: [0.10, 0.11, 0.15],
	face: [0.54, 0.58, 0.66],
	inset: [0.47, 0.51, 0.60],
	highlight: [0.82, 0.86, 0.92],
	shadow: [0.28, 0.31, 0.39],
	accent: [0.35, 0.90, 1.00],
	accentCore: [0.85, 1.00, 1.00],
};

function blockPixel(x, y, withTopLight) {
	const S = BLOCK.size, last = S - 1;
	const outline = 3, bevel = 16;

	if (x < outline || y < outline || x > last - outline || y > last - outline) {
		return BLOCK.outline;
	}

	// 上の縁の光る線（足場の目印）。面取りの代わりに置く
	if (withTopLight) {
		const top = y - outline;
		if (top < 12) {
			const core = 1 - Math.abs(top - 5) / 6;
			return mix(BLOCK.accent, BLOCK.accentCore, clamp01(core * 1.4 - 0.4));
		}
		if (top < 15) {
			return BLOCK.outline;
		}
	}

	// 面取り。いちばん近い縁で、上と左は明るく、下と右は暗く（光は左上から）
	const dl = x - outline, dt = y - outline, dr = last - outline - x, db = last - outline - y;
	const m = Math.min(dl, dt, dr, db);
	if (m < bevel) {
		const t = m / bevel; // 外側 0 → 内側 1
		let edge;
		if (m === dt || m === dl) {
			edge = BLOCK.highlight;
		} else {
			edge = BLOCK.shadow;
		}
		// 光る線のあるブロックは、上の縁の面取りを描かない（線の下はすぐ板）
		if (withTopLight && m === dt) {
			edge = BLOCK.face;
		}
		return mix(edge, BLOCK.face, t * t * 0.6);
	}

	// 板。横に細い筋（ヘアライン）と、うっすらムラ
	const grain = (hash(y, 3) - 0.5) * 0.035 + (fbm(x / 40, y / 40, 7, 3) - 0.5) * 0.05;
	let c = [BLOCK.face[0] + grain, BLOCK.face[1] + grain, BLOCK.face[2] + grain];

	// 縁の近くはすこし暗く（くぼみの陰）
	const inner = m - bevel;
	if (inner < 6) {
		const k = 1 - inner / 6;
		c = mix(c, BLOCK.shadow, k * 0.25);
	}

	// はめ込みの溝（真ん中の一段低い板）。溝の上と左が暗く、下と右が明るい
	const lo = 70, hi = S - 1 - 70, groove = 4;
	const inBox = x >= lo && x <= hi && y >= lo && y <= hi;
	if (inBox) {
		const gl = x - lo, gt = y - lo, gr = hi - x, gb = hi - y;
		const g = Math.min(gl, gt, gr, gb);
		if (g < groove) {
			return (g === gt || g === gl) ? [0.20, 0.22, 0.29] : [0.74, 0.78, 0.85];
		}
		c = [BLOCK.inset[0] + grain, BLOCK.inset[1] + grain, BLOCK.inset[2] + grain];
	}

	// 四隅のリベット（左上から光の当たった丸い頭）
	const rivetInset = 38, rivetRadius = 7;
	for (const rx of [rivetInset, S - 1 - rivetInset]) {
		for (const ry of [rivetInset, S - 1 - rivetInset]) {
			const dx = x - rx, dy = y - ry;
			const d = Math.sqrt(dx * dx + dy * dy);
			if (d <= rivetRadius + 1.5) {
				if (d > rivetRadius) {
					return mix(BLOCK.outline, c, (d - rivetRadius) / 1.5);
				}
				const lit = clamp01(0.5 - (dx + dy) / (rivetRadius * 2.4));
				return mix(BLOCK.shadow, BLOCK.highlight, lit);
			}
		}
	}
	return c;
}

function writeBlock() {
	const dir = path.join(resources, "block");
	writeDds(path.join(dir, "block.dds"), BLOCK.size, [render(BLOCK.size, (x, y) => blockPixel(x, y, false))]);
	writeDds(path.join(dir, "block_top.dds"), BLOCK.size, [render(BLOCK.size, (x, y) => blockPixel(x, y, true))]);

	// 箱。エンジンは読むときに X を反転し、V を反転する（Assimp の FlipUVs）。
	// どの面も外から見て絵が正立するように、ゲームの座標（X 反転後）で UV を決めてから、ファイルには X を戻して書く。
	// 左右と前後の面は「上が +Y」、上の面は「上が奥（+Z）」。
	const faces = [
		// [名前, 法線(ゲーム座標), 4頂点(ゲーム座標。外から見て反時計回り), uv を決める関数]
		["+X", [1, 0, 0], [[1, -1, -1], [1, -1, 1], [1, 1, 1], [1, 1, -1]], (p) => [(p[2] + 1) / 2, (p[1] + 1) / 2]],
		["-X", [-1, 0, 0], [[-1, -1, 1], [-1, -1, -1], [-1, 1, -1], [-1, 1, 1]], (p) => [(1 - p[2]) / 2, (p[1] + 1) / 2]],
		["+Y", [0, 1, 0], [[-1, 1, -1], [1, 1, -1], [1, 1, 1], [-1, 1, 1]], (p) => [(p[0] + 1) / 2, (p[2] + 1) / 2]],
		["-Y", [0, -1, 0], [[-1, -1, 1], [1, -1, 1], [1, -1, -1], [-1, -1, -1]], (p) => [(p[0] + 1) / 2, (1 - p[2]) / 2]],
		["+Z", [0, 0, 1], [[1, -1, 1], [-1, -1, 1], [-1, 1, 1], [1, 1, 1]], (p) => [(1 - p[0]) / 2, (p[1] + 1) / 2]],
		["-Z", [0, 0, -1], [[-1, -1, -1], [1, -1, -1], [1, 1, -1], [-1, 1, -1]], (p) => [(p[0] + 1) / 2, (p[1] + 1) / 2]],
	];
	const lines = [
		"# 1辺2（-1〜+1）の箱。ステージのブロック1マス分（スケール1でちょうど1マス）",
		"# Convoy/tools/generate_environment.js が作る。どの面も外から見て絵が正立する UV",
		"mtllib block.mtl",
		"o block",
	];
	const vs = [], vts = [], vns = [], fs_ = [];
	faces.forEach(([name, n, quad, uv], fi) => {
		vns.push(`vn ${-n[0]} ${n[1]} ${n[2]}`);
		const base = vs.length;
		for (const p of quad) {
			vs.push(`v ${-p[0]} ${p[1]} ${p[2]}`); // ファイルは X を戻して書く
			const [u, v] = uv(p);
			vts.push(`vt ${u} ${v}`);
		}
		// 三角形の巻きは元の箱と同じ「ファイルの座標で、外向きの法線に対して右ねじ（反時計回り）」にそろえる
		const filePos = quad.map((q) => [-q[0], q[1], q[2]]);
		const e1 = filePos[1].map((v, k) => v - filePos[0][k]), e2 = filePos[2].map((v, k) => v - filePos[0][k]);
		const cross = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
		const outward = cross[0] * -n[0] + cross[1] * n[1] + cross[2] * n[2] > 0;
		const idx = outward ? [base + 1, base + 2, base + 3, base + 4] : [base + 4, base + 3, base + 2, base + 1];
		const f = (a, b, c) => `f ${a}/${a}/${fi + 1} ${b}/${b}/${fi + 1} ${c}/${c}/${fi + 1}`;
		fs_.push(`# ${name}`, f(idx[0], idx[1], idx[2]), f(idx[0], idx[2], idx[3]));
	});
	const obj = [...lines, ...vs, ...vts, ...vns, "usemtl block", ...fs_, ""].join("\r\n");
	fs.writeFileSync(path.join(dir, "block.obj"), obj);
	fs.writeFileSync(path.join(dir, "block.mtl"), ["newmtl block", "Kd 1 1 1", "map_Kd block.dds", ""].join("\r\n"));
	console.log("wrote block/block.obj, block/block.mtl");
}

// ---------------------------------------------------------------- 空
const NIGHT = {
	zenith: [0.015, 0.02, 0.07],
	sky: [0.05, 0.06, 0.17],
	glow: [0.17, 0.14, 0.32],
	cloud: [0.11, 0.11, 0.24],
	moon: [0.96, 0.94, 0.86],
	moonHalo: [0.22, 0.24, 0.42],
	farCity: [0.075, 0.075, 0.16],
	nearCity: [0.025, 0.025, 0.06],
	windowWarm: [1.0, 0.78, 0.40],
	windowCool: [0.45, 0.85, 1.0],
	beacon: [1.0, 0.25, 0.2],
	windowRate: 0.16,
	stars: true,
};
const ALERT = {
	zenith: [0.04, 0.005, 0.02],
	sky: [0.14, 0.02, 0.06],
	glow: [0.30, 0.05, 0.09],
	cloud: [0.22, 0.04, 0.08],
	moon: [1.0, 0.55, 0.42],
	moonHalo: [0.36, 0.07, 0.10],
	farCity: [0.10, 0.025, 0.05],
	nearCity: [0.03, 0.006, 0.015],
	windowWarm: [1.0, 0.45, 0.25],
	windowCool: [1.0, 0.25, 0.25],
	beacon: [1.0, 0.2, 0.15],
	windowRate: 0.10,
	stars: false,
};

/// 月の位置（方位・仰角。ラジアン）と見かけの半径。正面（+Z）の右上に見える
const MOON = { az: 0.42, el: 0.24, radius: 0.05 };

/// ビルの並び1列。方位 a のビルの高さ（仰角）と、窓の格子での位置
function building(a, width, maxHeight, minHeight, seed) {
	const col = Math.floor(a / width);
	const local = a / width - col;
	// ビルとビルのすき間
	const gap = hash(col, seed, 1) * 0.25;
	if (local < gap * 0.5 || local > 1 - gap * 0.5) {
		return { height: minHeight * 0.4, col, local, isGap: true };
	}
	const h = minHeight + Math.pow(hash(col, seed), 1.6) * (maxHeight - minHeight);
	return { height: h, col, local, isGap: false };
}

function skyColor(d, P) {
	const el = Math.asin(Math.max(-1, Math.min(1, d[1])));
	const az = Math.atan2(d[0], d[2]);

	// --- 空のグラデーション（地平線の上は街明かりで少し明るい） ---
	let c;
	if (el > 0) {
		c = mix(P.sky, P.zenith, smooth(0.15, 1.0, el));
		c = mix(c, P.glow, (1 - smooth(0.0, 0.32, el)) * 0.9);
	} else {
		c = P.glow;
	}

	// --- 星（上のほうほど多い） ---
	if (P.stars && el > 0.08) {
		const cell = 0.012;
		const sx = Math.floor(az / cell), sy = Math.floor(el / cell);
		if (hash(sx, sy, 41) > 0.985) {
			const cx = (sx + 0.2 + hash(sx, sy, 42) * 0.6) * cell, cy = (sy + 0.2 + hash(sx, sy, 43) * 0.6) * cell;
			const dist = Math.hypot((az - cx) * Math.cos(el), el - cy);
			const b = clamp01(1 - dist / (cell * 0.18)) * smooth(0.08, 0.3, el) * (0.5 + hash(sx, sy, 44) * 0.5);
			c = mix(c, [0.9, 0.92, 1.0], b);
		}
	}

	// --- 薄い雲（横に流れる帯） ---
	if (el > 0.02) {
		const n = fbm(az * 3.0, el * 9.0, 5, 5);
		const band = smooth(0.52, 0.75, n) * (1 - smooth(0.25, 0.6, el)) * smooth(0.02, 0.1, el);
		c = mix(c, P.cloud, band * 0.7);
	}

	// --- 月と光の輪 ---
	const md = Math.hypot((az - MOON.az) * Math.cos(el), el - MOON.el);
	if (md < MOON.radius) {
		const crater = fbm(az * 60, el * 60, 9, 3);
		const rim = smooth(MOON.radius, MOON.radius * 0.85, md);
		const m = mix(P.moon, [P.moon[0] * 0.8, P.moon[1] * 0.8, P.moon[2] * 0.82], smooth(0.45, 0.7, crater));
		c = mix(c, m, rim);
	} else {
		const halo = Math.exp(-(md - MOON.radius) / 0.07) * 0.6;
		c = [c[0] + P.moonHalo[0] * halo, c[1] + P.moonHalo[1] * halo, c[2] + P.moonHalo[2] * halo];
	}

	// --- 遠くのビル街（奥の列は明るめで窓が少ない、手前の列は暗く窓が多い） ---
	const far = building(az, 0.045, 0.14, 0.035, 11);
	if (el < far.height) {
		c = P.farCity;
		const wx = Math.floor(far.local * 6), wy = Math.floor(el / 0.008);
		if (!far.isGap && hash(far.col, wx, wy, 13) < P.windowRate * 0.45) {
			const fx = far.local * 6 - wx, fy = el / 0.008 - wy;
			if (fx > 0.25 && fx < 0.75 && fy > 0.3 && fy < 0.7) {
				c = mix(P.farCity, hash(far.col, wy, 14) < 0.6 ? P.windowWarm : P.windowCool, 0.35);
			}
		}
		// 屋上の赤い灯（航空障害灯）
		if (!far.isGap && hash(far.col, 15) > 0.7 && Math.abs(far.local - 0.5) < 0.06 && Math.abs(el - far.height - 0.004) < 0.004) {
			c = P.beacon;
		}
	}
	const near = building(az + 0.013, 0.06, 0.085, 0.015, 21);
	if (el < near.height) {
		c = P.nearCity;
		// 窓は地平線より上だけ（下はゲームの手前になるので静かにしておく）
		if (!near.isGap && el > 0.0) {
			const wx = Math.floor(near.local * 7), wy = Math.floor(el / 0.007);
			const fx = near.local * 7 - wx, fy = el / 0.007 - wy;
			if (fx > 0.22 && fx < 0.78 && fy > 0.28 && fy < 0.72 && hash(near.col, wx, wy, 23) < P.windowRate) {
				const warm = hash(near.col, wy >> 2, 24) < 0.65;
				c = mix(P.nearCity, warm ? P.windowWarm : P.windowCool, 0.3 + hash(near.col, wx, wy, 25) * 0.3);
			}
		}
	}
	// 街の足元は明かりのもやで少しかすむ
	const haze = (1 - smooth(-0.02, 0.06, el)) * smooth(-0.3, 0.0, el);
	c = mix(c, P.glow, haze * 0.35);
	// 地平線より下は街の底。下へ行くほど暗く
	if (el < 0) {
		c = mix(c, [P.zenith[0] * 0.5, P.zenith[1] * 0.5, P.zenith[2] * 0.5], smooth(0.0, -0.35, el));
	}
	return c;
}

function writeSky(file, palette, size) {
	// D3D のキューブマップの面の並び（+X, -X, +Y, -Y, +Z, -Z）と、面の上の (u, v)（右・下が正）から向きへ
	const dirs = [
		(u, v) => [1, -v, -u],
		(u, v) => [-1, -v, u],
		(u, v) => [u, 1, v],
		(u, v) => [u, -1, -v],
		(u, v) => [u, -v, 1],
		(u, v) => [-u, -v, -1],
	];
	const faces = dirs.map((dirOf) => render(size, (x, y) => {
		// 1ピクセルを 2x2 で取って平均（細い窓や星のギザギザを抑える）
		let sum = [0, 0, 0];
		for (const [ox, oy] of [[0.25, 0.25], [0.75, 0.25], [0.25, 0.75], [0.75, 0.75]]) {
			const u = ((x + ox) / size) * 2 - 1, v = ((y + oy) / size) * 2 - 1;
			const d = dirOf(u, v);
			const len = Math.hypot(d[0], d[1], d[2]);
			const c = skyColor([d[0] / len, d[1] / len, d[2] / len], palette);
			sum = [sum[0] + c[0], sum[1] + c[1], sum[2] + c[2]];
		}
		return [sum[0] / 4, sum[1] / 4, sum[2] / 4];
	}));
	writeDds(file, size, faces);
}

writeBlock();
writeSky(path.join(resources, "skybox", "night_city.dds"), NIGHT, 1024);
writeSky(path.join(resources, "skybox", "boss_alert.dds"), ALERT, 1024);
