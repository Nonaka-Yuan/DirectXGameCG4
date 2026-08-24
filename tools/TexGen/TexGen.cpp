// 地面タイルと空のキューブマップを手続き的に生成して DDS に書き出すツール。
//
// ゲーム本体からは完全に独立していて、resources/ 以下の dds を作り直したいときだけ動かします。
// ビルドと実行は tools/TexGen/build.ps1 から。
//
// なぜ手続き生成なのか:
//   - 画像編集ソフトを介さずにパラメータ（タイルの割付・空の色・雲量）を数値で追い込める
//   - ミップマップを「縮小」ではなく各解像度でのスーパーサンプリングで作れるので、
//     遠景でのモアレやリンギングが出ない
//   - キューブマップを面ごとに方向ベクトルから直接評価するので、面の継ぎ目が原理的に生じない

#include <DirectXTex.h>

#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace DirectX;

namespace {

	// ============================================================ 出力仕様
	//
	// 地面: 1タイル = 64 ワールドユニット（機体全高は約10ユニット）。
	//       タイルの中を 8x8 の敷板に割るので、敷板1枚は 8 ユニット ≒ 機体1体分。
	//       この「機体1体 = 敷板1枚」が、移動速度と敵との距離を目で読むための基準になります。
	constexpr int kGroundSize = 2048;   // テクスチャ解像度
	constexpr int kGroundSlabs = 8;     // 1タイルあたりの敷板の数

	// 空: グラデーションが支配的なので解像度は要らない。512/面で十分。
	constexpr int kSkyFace = 512;

	// 太陽の方向。GameScene.cpp の DirectionalLight direction = (0, -1, 0.5) の逆向きに合わせています。
	// ここがズレると「空の明るい方向」と「機体に当たる光の方向」が食い違って一気に嘘くさくなります。
	constexpr double kSunDirX = 0.0;
	constexpr double kSunDirY = 1.0;
	constexpr double kSunDirZ = -0.5;

	// ============================================================ 数値まわり

	struct Vec3 {
		double x = 0.0, y = 0.0, z = 0.0;
	};

	inline Vec3 operator+(const Vec3& a, const Vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	inline Vec3 operator*(const Vec3& a, double s) { return { a.x * s, a.y * s, a.z * s }; }

	inline double Saturate(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }
	inline double Lerp(double a, double b, double t) { return a + (b - a) * t; }
	inline Vec3 Lerp(const Vec3& a, const Vec3& b, double t) { return { Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t) }; }

	inline double SmoothStep(double edge0, double edge1, double v) {
		if (edge0 == edge1) { return v < edge0 ? 0.0 : 1.0; }
		double t = Saturate((v - edge0) / (edge1 - edge0));
		return t * t * (3.0 - 2.0 * t);
	}

	inline Vec3 Normalize(const Vec3& v) {
		double len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		if (len <= 0.0) { return { 0.0, 1.0, 0.0 }; }
		return v * (1.0 / len);
	}

	inline double Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	// sRGB <-> リニアの変換。
	// 色の合成は必ずリニアで行い、書き出す直前だけ sRGB に戻します。
	// （sRGB値のまま平均するとミップマップが暗くなります）
	inline double FromSrgb(double s) {
		return (s <= 0.04045) ? (s / 12.92) : std::pow((s + 0.055) / 1.055, 2.4);
	}

	inline double ToSrgb(double linear) {
		double c = Saturate(linear);
		return (c <= 0.0031308) ? (c * 12.92) : (1.055 * std::pow(c, 1.0 / 2.4) - 0.055);
	}

	inline uint8_t ToSrgb8(double linear) {
		return static_cast<uint8_t>(std::lround(ToSrgb(linear) * 255.0));
	}

	// ============================================================ 出力ガンマの打ち消し
	//
	// EwanEngine は最終出力を DXGI_FORMAT_R8G8B8A8_UNORM（非sRGB）に書いています
	// （DirectXCommon.cpp のスワップチェーン・RTV・オフスクリーンRT すべて）。
	// シェーダがリニア空間で計算した結果が、sRGB へエンコードされないまま画素値になるため、
	// 描いたつもりより暗く表示されます。実測でも:
	//     地面   実測 (68,70,76)     ... リニアそのまま出力の予測 69 と一致
	//     空     実測 (144,171,206)  ... 同 (157,182,201) と概ね一致
	//
	// エンジン側を直すと既存のアセットすべての見え方が変わるので、ここではテクスチャ側で
	// 先に打ち消しておきます。この下の色指定は「画面でこう見えてほしい sRGB 値」を意味します。
	//
	// ★ エンジンを sRGB のレンダーターゲットに直したら、このフラグを false にして
	//    生成し直してください。そのままだと地面も空も白飛びします。
	constexpr bool kCompensateMissingGamma = true;

	// 地面（法線 +Y）が受ける平行光の強さ。
	// GameScene の direction=(0,-1,0.5) と Object3d.PS の HalfLambert から決まる定数です:
	//     NdotL = 0.894 -> pow(NdotL * 0.5 + 0.5, 2) = 0.897
	// 地面の画素は「テクスチャ色 x この係数」で決まるので、その分も先に割り戻します。
	constexpr double kGroundLightFactor = 0.897;

	// 無照明のもの（スカイボックス、フィールド制限のリング）はライティングの割り戻しが不要。
	// サンプルした値がそのまま画面に出る（加算合成なら「画面に足される量」になる）
	constexpr double kUnlitLightFactor = 1.0;

	/// 生成した色（リニア）を、実際に DDS へ焼く値へ変換します。
	/// compensate が false なら何もしないので、プレビューPNGは「狙った見た目」のまま出ます。
	inline Vec3 ApplyOutputCompensation(const Vec3& linear, double lightFactor, bool compensate) {
		if (!compensate || !kCompensateMissingGamma) { return linear; }
		return { ToSrgb(linear.x) / lightFactor, ToSrgb(linear.y) / lightFactor, ToSrgb(linear.z) / lightFactor };
	}

	// 見た目を決める色は sRGB の 0-255 で書いたほうが直感的なので、そこからリニアに変換して使う
	inline Vec3 SrgbColor(int r, int g, int b) {
		return { FromSrgb(r / 255.0), FromSrgb(g / 255.0), FromSrgb(b / 255.0) };
	}

	// ============================================================ ノイズ

	inline uint32_t HashU32(uint32_t x) {
		x ^= x >> 16; x *= 0x7feb352dU;
		x ^= x >> 15; x *= 0x846ca68bU;
		x ^= x >> 16;
		return x;
	}

	inline int WrapInt(int v, int period) {
		int r = v % period;
		return (r < 0) ? (r + period) : r;
	}

	inline double HashLattice(int x, int y, uint32_t seed) {
		uint32_t h = HashU32(static_cast<uint32_t>(x) * 0x27d4eb2dU ^ static_cast<uint32_t>(y) * 0x165667b1U ^ seed);
		return static_cast<double>(h) * (1.0 / 4294967296.0);
	}

	// period でラップする値ノイズ。period を格子数と一致させることでタイル境界が繋がります。
	double ValueNoise(double x, double y, int period, uint32_t seed) {
		double fx = std::floor(x), fy = std::floor(y);
		int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
		double tx = x - fx, ty = y - fy;
		tx = tx * tx * (3.0 - 2.0 * tx);
		ty = ty * ty * (3.0 - 2.0 * ty);

		int x0 = WrapInt(ix, period), x1 = WrapInt(ix + 1, period);
		int y0 = WrapInt(iy, period), y1 = WrapInt(iy + 1, period);

		double v00 = HashLattice(x0, y0, seed);
		double v10 = HashLattice(x1, y0, seed);
		double v01 = HashLattice(x0, y1, seed);
		double v11 = HashLattice(x1, y1, seed);

		return Lerp(Lerp(v00, v10, tx), Lerp(v01, v11, tx), ty);
	}

	// x,y は 0-1 の UV 前提。basePeriod がタイル内の最低周波数の格子数になります。
	double Fbm(double x, double y, int octaves, int basePeriod, uint32_t seed) {
		double sum = 0.0, amp = 0.5, norm = 0.0;
		int period = basePeriod;
		double freq = static_cast<double>(basePeriod);
		for (int i = 0; i < octaves; ++i) {
			sum += amp * ValueNoise(x * freq, y * freq, period, seed + static_cast<uint32_t>(i) * 131U);
			norm += amp;
			amp *= 0.5;
			freq *= 2.0;
			period *= 2;
		}
		return sum / norm;
	}

	// タイル性が要らない場所（空）用。周期を巨大にして事実上の非周期にします。
	constexpr int kNoPeriod = 1 << 22;

	double FbmFree(double x, double y, int octaves, uint32_t seed) {
		double sum = 0.0, amp = 0.5, norm = 0.0, freq = 1.0;
		for (int i = 0; i < octaves; ++i) {
			sum += amp * ValueNoise(x * freq, y * freq, kNoPeriod, seed + static_cast<uint32_t>(i) * 977U);
			norm += amp;
			amp *= 0.5;
			freq *= 2.0;
		}
		return sum / norm;
	}

	// ============================================================ 並列実行

	template <class F>
	void ParallelForRows(int rowCount, F body) {
		unsigned threadCount = std::thread::hardware_concurrency();
		if (threadCount == 0) { threadCount = 4; }
		threadCount = (std::min)(threadCount, static_cast<unsigned>((std::max)(1, rowCount)));

		std::vector<std::thread> workers;
		workers.reserve(threadCount);
		for (unsigned i = 0; i < threadCount; ++i) {
			int begin = static_cast<int>(static_cast<int64_t>(rowCount) * i / threadCount);
			int end = static_cast<int>(static_cast<int64_t>(rowCount) * (i + 1) / threadCount);
			workers.emplace_back([=]() {
				for (int y = begin; y < end; ++y) { body(y); }
				});
		}
		for (auto& w : workers) { w.join(); }
	}

	// ============================================================ 地面（コンクリート平原）

	// 色はすべて「画面でこう見えてほしい sRGB 値」。ApplyOutputCompensation で焼く値へ変換されます。
	//
	// 明るさを中間トーンに抑えているのは意図的です。ビーム・被弾の火花・バーニアはすべて加算合成なので、
	// 地面が明るいほど乗せた光が埋もれます（docs/Roadmap.md の「既知の割り切り」に挙がっていた項目）。
	// 彩度も落としてあります。背景が無彩色なほど、彩度の高いエフェクトが前に出ます。
	const Vec3 kConcreteBase = SrgbColor(104, 106, 110);  // コンクリの地色
	const Vec3 kJointColor = SrgbColor(58, 60, 64);       // 敷板の目地
	const Vec3 kPaintColor = SrgbColor(178, 179, 172);    // 区画の白線（褪せた塗装）

	/// UV(0-1, 周期1) を受け取って、その位置の地面色をリニアで返します。
	Vec3 GroundLinear(double u, double v) {
		// --- 敷板の割付 ---------------------------------------------------
		double su = u * kGroundSlabs;
		double sv = v * kGroundSlabs;
		int slabX = static_cast<int>(std::floor(su));
		int slabY = static_cast<int>(std::floor(sv));
		double fu = su - std::floor(su);
		double fv = sv - std::floor(sv);

		// 目地はまっすぐ引くと CG くさいので、低周波ノイズで数ミリ揺らす
		double wobble = (Fbm(u, v, 3, 16, 7717U) - 0.5) * 0.012;
		double distU = (std::min)(fu, 1.0 - fu) + wobble;
		double distV = (std::min)(fv, 1.0 - fv) + wobble;
		double edgeDist = (std::min)(distU, distV);

		constexpr double kJointWidth = 0.030;  // 敷板の3%（= 約0.24ユニット ≒ 実寸40cmの目地）
		double joint = 1.0 - SmoothStep(kJointWidth * 0.45, kJointWidth, edgeDist);

		// --- 敷板ごとの個体差 ---------------------------------------------
		// 打設ロットの違いに相当する明度差。これが無いと巨大な一枚板に見えます。
		double slabTint = (HashLattice(WrapInt(slabX, kGroundSlabs), WrapInt(slabY, kGroundSlabs), 4211U) - 0.5) * 0.15;

		// --- 汚し ---------------------------------------------------------
		double stainLow = Fbm(u, v, 4, 2, 1013U);    // 大きなムラ。タイルの繰り返し感を壊す主役
		double stainMid = Fbm(u, v, 4, 12, 2029U);   // 中くらいの染み
		double grain = Fbm(u, v, 2, 96, 3037U);      // ごく細かい粒。強くすると遠景でジャリつくので控えめに

		double brightness = 1.0
			+ slabTint
			+ (stainLow - 0.5) * 0.55
			+ (stainMid - 0.5) * 0.24
			+ (grain - 0.5) * 0.07;

		Vec3 color = kConcreteBase * brightness;

		// --- 目地とその周りの落ち込み -------------------------------------
		// 目地の直近をうっすら暗くしておくと、ライティング無しでも板の厚みが出ます。
		double ambientOcclusion = 1.0 - SmoothStep(kJointWidth * 3.2, kJointWidth, edgeDist) * 0.10;
		color = color * ambientOcclusion;

		// --- ひび割れ -----------------------------------------------------
		// カメラ距離17ユニットだと足元の敷板は画面上でかなり大きくなります。
		// 目地とムラだけでは板の内側が空くので、一部の敷板にひびを1本走らせます。
		if (HashLattice(WrapInt(slabX, kGroundSlabs), WrapInt(slabY, kGroundSlabs), 9137U) > 0.55) {
			double angle = HashLattice(slabX, slabY, 9138U) * 3.14159265358979323846;
			double cx = 0.25 + HashLattice(slabX, slabY, 9139U) * 0.50;
			double cy = 0.25 + HashLattice(slabX, slabY, 9140U) * 0.50;
			double dx = fu - cx;
			double dy = fv - cy;

			double sinA = std::sin(angle);
			double cosA = std::cos(angle);
			// 直線からの距離。ノイズで蛇行させないと定規で引いた線になります。
			double across = dx * sinA - dy * cosA + (Fbm(u, v, 3, 40, 9141U) - 0.5) * 0.09;
			double along = dx * cosA + dy * sinA;

			double crack = 1.0 - SmoothStep(0.0015, 0.0075, std::fabs(across));
			crack *= 1.0 - SmoothStep(0.12, 0.34, std::fabs(along));  // 敷板の中で始まって中で終わる
			color = Lerp(color, kJointColor * 1.2, crack * 0.55);
		}

		color = Lerp(color, kJointColor * (0.9 + stainLow * 0.2), joint);

		// --- 64ユニット周期の区画ライン -----------------------------------
		// 敷板の目地とは別に、もっと粗い格子を1段入れます。
		// 遠くまで伸びるこのラインが、移動時のスピード感と敵との距離感を作ります。
		// 目地と重ならないよう、あえて敷板の中央（0.5625 = 4.5枚目）を通します。
		constexpr double kLineCenter = 0.5 + 0.5 / kGroundSlabs;
		constexpr double kLineHalfWidth = 0.0075;  // 全体の0.75% = 約0.96ユニット幅（実寸1.7mの区画線相当）
		double lineU = 1.0 - SmoothStep(kLineHalfWidth * 0.55, kLineHalfWidth, std::fabs(u - kLineCenter));
		double lineV = 1.0 - SmoothStep(kLineHalfWidth * 0.55, kLineHalfWidth, std::fabs(v - kLineCenter));
		double line = (std::max)(lineU, lineV);

		// 塗装は均一に残らない。剥がれをノイズで抜くと一気に馴染みます。
		double paintWear = SmoothStep(0.18, 0.50, Fbm(u, v, 4, 24, 5051U));
		color = Lerp(color, kPaintColor * (0.88 + stainLow * 0.24), line * paintWear * 0.92);

		return color;
	}

	// ============================================================ 空（都市の地平線つき）

	const Vec3 kZenith = SrgbColor(40, 96, 190);         // 天頂
	const Vec3 kSkyMid = SrgbColor(120, 168, 224);       // 中空。天頂とヘイズの間をここで繋ぐ
	const Vec3 kHorizonHaze = SrgbColor(206, 220, 233);  // 地平線のヘイズ
	// 下半球。farZ=1000 で地面が切れた先に覗く帯でもあるので、地面の見え方に寄せておくと継ぎ目が消えます
	const Vec3 kGroundHaze = SrgbColor(112, 114, 117);
	const Vec3 kSunColor = SrgbColor(255, 246, 224);
	const Vec3 kCloudLit = SrgbColor(252, 252, 250);
	const Vec3 kCloudShadow = SrgbColor(126, 142, 172);
	const Vec3 kCityColor = SrgbColor(96, 118, 152);     // 遠景ビル。ヘイズに溶かすので彩度は低い

	/// 方向ベクトル（正規化済み）を受け取って、その方向の空の色をリニアで返します。
	Vec3 SkyLinear(const Vec3& dir) {
		static const Vec3 sunDir = Normalize({ kSunDirX, kSunDirY, kSunDirZ });

		// --- 天頂から地平線へのグラデーション -----------------------------
		Vec3 color;
		if (dir.y >= 0.0) {
			// ヘイズ -> 中空 -> 天頂の2段。1段の pow だけで繋ぐと、
			// ヘイズが空全体に回って青が消え、白っぽい空になります。
			double t = Saturate(dir.y);
			double hazeBand = 1.0 - SmoothStep(0.0, 0.30, t);        // 地平線側の厚いヘイズ
			double zenithBand = SmoothStep(0.16, 0.85, t);           // 天頂側の濃い青
			color = Lerp(kSkyMid, kZenith, zenithBand);
			color = Lerp(color, kHorizonHaze, hazeBand);
		} else {
			// 下半球。地面（無限に広い板）でほぼ隠れますが、
			// Object3d.PS の environmentCoefficient で機体に映り込むので手は抜けません。
			// farZ=1000 で地面が切れた先に見える帯でもあるので、地面の色に寄せて継ぎ目を消します。
			double t = SmoothStep(-0.01, -0.40, dir.y);
			color = Lerp(kHorizonHaze, kGroundHaze, t);
		}

		// --- 太陽 ---------------------------------------------------------
		// ハローを広げすぎると空全体が白飛びして青が死にます。狭く、強く。
		double sunDot = Saturate(Dot(dir, sunDir));
		double halo = std::pow(sunDot, 24.0) * 0.22 + std::pow(sunDot, 400.0) * 0.70;
		double disc = SmoothStep(0.99930, 0.99960, sunDot) * 2.2;
		double aboveHorizon = SmoothStep(-0.02, 0.06, dir.y);
		color = color + kSunColor * ((halo + disc) * aboveHorizon);

		// --- 雲 -----------------------------------------------------------
		// 視線を高さ一定の雲平面に投影します。地平線に近いほど投影が引き伸ばされ、
		// 雲が自然に潰れて密に見えます。
		// フェードの下端(0.05)は下のクランプ値(0.03)より上に取ります。
		// クランプが効いている領域では dir.y が変わっても投影先が動かないため、
		// そこに雲を出すと地平線から垂れ下がる縦縞になります。
		double cloudFade = SmoothStep(0.05, 0.20, dir.y);
		if (cloudFade > 0.0) {
			// kCloudScale は「雲平面までの距離」に相当します。
			// 小さくすると雲が近く=巨大になり、数個で空が埋まってしまいます。
			constexpr double kCloudScale = 2.2;
			// 1/dir.y の発散を止めるための下限
			double denom = (std::max)(dir.y, 0.03);
			double px = dir.x / denom * kCloudScale;
			double pz = dir.z / denom * kCloudScale;

			// ドメインワープを1回かけて、直線的なノイズをもこもこした形に崩す
			double warpX = FbmFree(px * 0.5 + 11.3, pz * 0.5 + 4.7, 3, 8081U) - 0.5;
			double warpZ = FbmFree(px * 0.5 - 7.1, pz * 0.5 + 19.2, 3, 9091U) - 0.5;
			px += warpX * 1.2;
			pz += warpZ * 1.2;

			double density = FbmFree(px, pz, 6, 6067U);

			// fbm の平均は 0.5 付近。ここより上げるほど雲が減って青空が広がります。
			constexpr double kCoverage = 0.60;
			// 遷移幅を狭くすると雲に輪郭が出ます。広いと「もや」にしか見えません。
			double shape = SmoothStep(kCoverage, kCoverage + 0.09, density);
			double amount = shape * cloudFade;

			if (amount > 0.0) {
				// 密度が高いところを明るく（太陽に向いた面）、薄い縁を影色に
				double litMix = SmoothStep(kCoverage + 0.03, kCoverage + 0.18, density);
				Vec3 cloud = Lerp(kCloudShadow, kCloudLit, litMix);

				// 太陽の側の雲だけ縁を明るくして立体感を出す
				cloud = cloud + kSunColor * (std::pow(sunDot, 16.0) * 0.30);

				color = Lerp(color, cloud, amount * 0.95);
			}
		}

		// --- 地平線の都市シルエット ---------------------------------------
		// 「ここは都市の上空だ」という情報を、ポリゴンを1枚も足さずに与えます。
		// ヘイズに強く溶かすので、遠景として自然に沈みます。
		{
			constexpr double kPi = 3.14159265358979323846;
			constexpr int kBlockCount = 130;  // 全周の分割数。減らすとビル1棟が大きくなる
			double azimuth = std::atan2(dir.z, dir.x);
			double a = (azimuth / (2.0 * kPi) + 0.5) * kBlockCount;

			// 奥行きを出すため2列に分けて描きます。奥の列は低く、より強くヘイズに沈めます。
			for (int layer = 0; layer < 2; ++layer) {
				bool isBack = (layer == 0);
				uint32_t seed = isBack ? 6421U : 8731U;
				double phase = isBack ? 0.37 : 0.0;  // 列をずらして棟が重ならないようにする
				double shifted = a + phase;
				int b = WrapInt(static_cast<int>(std::floor(shifted)), kBlockCount);
				double inside = shifted - std::floor(shifted);

				// ビル1棟の高さ（仰角ラジアン相当）と、区画内での占有幅
				double scale = isBack ? 0.60 : 1.0;
				double height = (0.004 + HashLattice(b, 0, seed) * 0.030) * scale;
				double width = 0.50 + HashLattice(b, 1, seed) * 0.42;
				double margin = (1.0 - width) * 0.5;

				bool inSilhouette = (inside > margin) && (inside < 1.0 - margin);
				if (inSilhouette && dir.y > -0.004 && dir.y < height) {
					// 上に行くほど霞ませる。屋上の線をくっきり出すと張りぼてに見えます。
					double solid = 1.0 - SmoothStep(height * 0.30, height * 1.02, dir.y);
					double strength = isBack ? 0.34 : 0.62;
					color = Lerp(color, kCityColor, solid * strength);
				}
			}
		}

		return color;
	}

	// ============================================================ フィールド制限のリング
	//
	// エクバのように「地面に敷く」方式なので、壁ではなく XZ平面 に寝かせた円環です。
	//
	// ジオメトリは**半径1の単位リング**として書き出します。実行時にフィールド半径で
	// スケールするので、ImGui で半径を変えてもリングの見た目が勝手に追従します。
	// ここで実寸を焼き込むと、必ず「制限の位置とリングの位置がズレている」が起きます。
	//
	// 描画は加算合成・無照明なので、テクスチャは**黒背景に赤**。
	// 黒いところは何も足されないので、アルファチャンネルは要りません。

	constexpr int kRingTextureSize = 512;
	constexpr int kRingSegments = 128;        // 円周の分割数
	constexpr double kRingInnerRatio = 0.945; // 内径 / 外径。半径220なら帯幅は約12ユニット（機体1体ぶん）
	constexpr int kRingUvRepeat = 64;         // 円周方向のパターン繰り返し数

	// 「画面にこれだけ足す」量として指定します（加算合成なので足し算の量そのもの）
	const Vec3 kRingEdgeColor = SrgbColor(215, 60, 38);   // 制限そのものを示す境界線
	const Vec3 kRingStripeColor = SrgbColor(120, 26, 16); // 内側のハザードストライプ
	const Vec3 kRingGlowColor = SrgbColor(34, 9, 6);      // 地面へ滲む赤み

	/// リングのUV(u:円周方向 0-1で1周期, v:0=内側 1=外側) から色をリニアで返します。
	Vec3 FieldRingLinear(double u, double v) {
		Vec3 color{};

		// --- 内側へ滲む赤み ---
		// 内縁を黒く落として、帯がぶつ切りに見えないようにします
		double glow = SmoothStep(0.0, 0.75, v);
		color = color + kRingGlowColor * (glow * glow);

		// --- ハザードストライプ ---
		// u に整数係数を掛けているので、u=0 と u=1 で必ず繋がります（円周の継ぎ目が出ない）
		{
			double band = SmoothStep(0.10, 0.30, v) * (1.0 - SmoothStep(0.72, 0.84, v));
			double phase = u * 3.0 + v * 1.1;
			double saw = phase - std::floor(phase);
			// 縞の縁を少しぼかす。硬いままだと斜めの階段が出ます
			double stripe = SmoothStep(0.06, 0.14, saw) * (1.0 - SmoothStep(0.44, 0.52, saw));
			color = color + kRingStripeColor * (stripe * band);
		}

		// --- 境界線 ---
		// 機体が止まるのはリングの外縁なので、一番強い線をそこに置きます
		{
			double line = SmoothStep(0.855, 0.895, v) * (1.0 - SmoothStep(0.965, 0.995, v));
			color = color + kRingEdgeColor * line;

			// 線のすぐ内側に薄いハロー。線1本だけだと板に貼った紙に見えます
			double halo = SmoothStep(0.70, 0.86, v) * (1.0 - SmoothStep(0.86, 0.90, v));
			color = color + kRingEdgeColor * (halo * 0.28);
		}

		return color;
	}

	/// 単位リングの .obj を書き出します。
	bool WriteFieldRingObj(const std::wstring& objPath, const char* mtlFileName, const char* materialName) {
		std::ofstream out(objPath);
		if (!out) {
			std::wprintf(L"  [ERROR] cannot open %s\n", objPath.c_str());
			return false;
		}


		out << "# CG4 - field limit ring (generated by tools/TexGen)\n";
		out << "# Unit ring on the XZ plane: outer radius 1.0, inner radius " << kRingInnerRatio << ".\n";
		out << "# Scale it by the field radius at runtime; do not bake real world units in here.\n";
		out << "# UV: u runs " << kRingUvRepeat << " times around the circumference, v goes 0 (inner) -> 1 (outer).\n";
		out << "#\n";
		out << "# The material name below must stay in sync with newmtl in the .mtl file.\n";
		out << "# assimp resolves the texture by matching these names, and a mismatch renders it white.\n";
		out << "mtllib " << mtlFileName << "\n";
		out << "o FieldLimitRing\n";

		out << std::fixed;
		out.precision(6);

		constexpr double kPi = 3.14159265358979323846;

		// 頂点。継ぎ目でUVを不連続にするため、0周目と最終周を別頂点として持ちます
		for (int i = 0; i <= kRingSegments; ++i) {
			double angle = 2.0 * kPi * i / kRingSegments;
			double cosA = std::cos(angle);
			double sinA = std::sin(angle);
			out << "v " << kRingInnerRatio * cosA << " 0.000000 " << kRingInnerRatio * sinA << "\n";
			out << "v " << cosA << " 0.000000 " << sinA << "\n";
		}
		for (int i = 0; i <= kRingSegments; ++i) {
			double u = static_cast<double>(kRingUvRepeat) * i / kRingSegments;
			out << "vt " << u << " 0.000000\n";
			out << "vt " << u << " 1.000000\n";
		}
		out << "vn 0.000000 1.000000 0.000000\n";
		out << "s 0\n";
		out << "usemtl " << materialName << "\n";

		// 面。ground.obj と同じ巻き順（真上から見て時計回り）にしないと、
		// Object3d パイプラインは CullMode=BACK なので上から見えなくなります。
		for (int i = 0; i < kRingSegments; ++i) {
			int innerA = 2 * i + 1;
			int outerA = 2 * i + 2;
			int innerB = 2 * (i + 1) + 1;
			int outerB = 2 * (i + 1) + 2;
			out << "f "
				<< innerA << "/" << innerA << "/1 "
				<< innerB << "/" << innerB << "/1 "
				<< outerB << "/" << outerB << "/1 "
				<< outerA << "/" << outerA << "/1\n";
		}

		std::wprintf(L"  -> %s  (%d segments)\n", objPath.c_str(), kRingSegments);
		return true;
	}

	bool WriteFieldRingMtl(const std::wstring& mtlPath, const char* materialName, const char* textureFileName) {
		std::ofstream out(mtlPath);
		if (!out) {
			std::wprintf(L"  [ERROR] cannot open %s\n", mtlPath.c_str());
			return false;
		}

		out << "# CG4 - field limit ring material (generated by tools/TexGen)\n";
		out << "# Drawn additively and unlit, so the texture is red on black and needs no alpha channel.\n";
		out << "# The name below must stay in sync with usemtl in the .obj file.\n";
		out << "newmtl " << materialName << "\n";
		out << "Ka 1.000000 1.000000 1.000000\n";
		out << "Kd 1.000000 1.000000 1.000000\n";
		out << "d 1.000000\n";
		out << "illum 1\n";
		out << "map_Kd " << textureFileName << "\n";

		std::wprintf(L"  -> %s\n", mtlPath.c_str());
		return true;
	}

	// ============================================================ 画像の書き込み

	// ミップマップは「元画像を縮小」ではなく、各解像度でスーパーサンプリングして作ります。
	// 縮小フィルタ由来のリンギングが乗らないので、遠景の地面がとても素直になります。
	int SuperSampleCount(int baseSize, int currentSize, int baseSamples, int maxSamples) {
		int ratio = (std::max)(1, baseSize / (std::max)(1, currentSize));
		return (std::min)(maxSamples, (std::max)(baseSamples, baseSamples * ratio));
	}

	void FillGroundImage(const Image& img, int sampleCount, bool compensate) {
		const double invSamples = 1.0 / static_cast<double>(sampleCount * sampleCount);
		ParallelForRows(static_cast<int>(img.height), [&](int y) {
			uint8_t* row = img.pixels + static_cast<size_t>(y) * img.rowPitch;
			for (int x = 0; x < static_cast<int>(img.width); ++x) {
				Vec3 acc{};
				for (int sy = 0; sy < sampleCount; ++sy) {
					for (int sx = 0; sx < sampleCount; ++sx) {
						double u = (x + (sx + 0.5) / sampleCount) / static_cast<double>(img.width);
						double v = (y + (sy + 0.5) / sampleCount) / static_cast<double>(img.height);
						acc = acc + GroundLinear(u, v);
					}
				}
				// 平均はリニアのまま取り（そうしないとミップが暗くなる）、打ち消しは最後に一度だけ
				acc = ApplyOutputCompensation(acc * invSamples, kGroundLightFactor, compensate);
				row[x * 4 + 0] = ToSrgb8(acc.x);
				row[x * 4 + 1] = ToSrgb8(acc.y);
				row[x * 4 + 2] = ToSrgb8(acc.z);
				row[x * 4 + 3] = 255;
			}
			});
	}

	void FillFieldRingImage(const Image& img, int sampleCount, bool compensate) {
		const double invSamples = 1.0 / static_cast<double>(sampleCount * sampleCount);
		ParallelForRows(static_cast<int>(img.height), [&](int y) {
			uint8_t* row = img.pixels + static_cast<size_t>(y) * img.rowPitch;
			for (int x = 0; x < static_cast<int>(img.width); ++x) {
				Vec3 acc{};
				for (int sy = 0; sy < sampleCount; ++sy) {
					for (int sx = 0; sx < sampleCount; ++sx) {
						double u = (x + (sx + 0.5) / sampleCount) / static_cast<double>(img.width);
						double v = (y + (sy + 0.5) / sampleCount) / static_cast<double>(img.height);
						acc = acc + FieldRingLinear(u, v);
					}
				}
				acc = ApplyOutputCompensation(acc * invSamples, kUnlitLightFactor, compensate);
				row[x * 4 + 0] = ToSrgb8(acc.x);
				row[x * 4 + 1] = ToSrgb8(acc.y);
				row[x * 4 + 2] = ToSrgb8(acc.z);
				// 加算合成で「足さない」を表すのは黒であってアルファではありません。
				// ここを0にすると Object3d.PS のアルファテスト(a <= 0.5 で discard)に丸ごと落ちます。
				row[x * 4 + 3] = 255;
			}
			});
	}

	// キューブマップの面インデックス -> 方向ベクトル（D3D/DDS の並び: +X, -X, +Y, -Y, +Z, -Z）
	Vec3 CubeDirection(int face, double s, double t) {
		double uc = 2.0 * s - 1.0;
		double vc = 2.0 * t - 1.0;
		switch (face) {
		case 0:  return Normalize({ 1.0, -vc, -uc });
		case 1:  return Normalize({ -1.0, -vc,  uc });
		case 2:  return Normalize({ uc,  1.0,  vc });
		case 3:  return Normalize({ uc, -1.0, -vc });
		case 4:  return Normalize({ uc, -vc,  1.0 });
		default: return Normalize({ -uc, -vc, -1.0 });
		}
	}

	void FillSkyImage(const Image& img, int face, int sampleCount, bool compensate) {
		const double invSamples = 1.0 / static_cast<double>(sampleCount * sampleCount);
		ParallelForRows(static_cast<int>(img.height), [&](int y) {
			uint8_t* row = img.pixels + static_cast<size_t>(y) * img.rowPitch;
			for (int x = 0; x < static_cast<int>(img.width); ++x) {
				Vec3 acc{};
				for (int sy = 0; sy < sampleCount; ++sy) {
					for (int sx = 0; sx < sampleCount; ++sx) {
						double s = (x + (sx + 0.5) / sampleCount) / static_cast<double>(img.width);
						double t = (y + (sy + 0.5) / sampleCount) / static_cast<double>(img.height);
						acc = acc + SkyLinear(CubeDirection(face, s, t));
					}
				}
				acc = ApplyOutputCompensation(acc * invSamples, kUnlitLightFactor, compensate);
				row[x * 4 + 0] = ToSrgb8(acc.x);
				row[x * 4 + 1] = ToSrgb8(acc.y);
				row[x * 4 + 2] = ToSrgb8(acc.z);
				row[x * 4 + 3] = 255;
			}
			});
	}

	// ============================================================ 保存

	bool CompressAndSave(const ScratchImage& source, DXGI_FORMAT format, const wchar_t* outPath) {
		ScratchImage compressed;
		// TEX_COMPRESS_SRGB: 圧縮誤差の評価をリニア空間で行わせる（texconv と同じ挙動）
		HRESULT hr = Compress(
			source.GetImages(), source.GetImageCount(), source.GetMetadata(),
			format, TEX_COMPRESS_SRGB | TEX_COMPRESS_PARALLEL, TEX_THRESHOLD_DEFAULT, compressed);
		if (FAILED(hr)) {
			std::wprintf(L"  [ERROR] Compress failed: 0x%08X\n", static_cast<unsigned>(hr));
			return false;
		}

		hr = SaveToDDSFile(
			compressed.GetImages(), compressed.GetImageCount(), compressed.GetMetadata(),
			DDS_FLAGS_NONE, outPath);
		if (FAILED(hr)) {
			std::wprintf(L"  [ERROR] SaveToDDSFile failed: 0x%08X\n", static_cast<unsigned>(hr));
			return false;
		}

		const TexMetadata& meta = compressed.GetMetadata();
		std::wprintf(L"  -> %s  (%zux%zu, %zu mips, %zu images)\n",
			outPath, meta.width, meta.height, meta.mipLevels, compressed.GetImageCount());
		return true;
	}

	// ============================================================ 生成本体

	bool BuildGround(const wchar_t* outPath) {
		std::wprintf(L"[ground] generating %dx%d ...\n", kGroundSize, kGroundSize);

		ScratchImage image;
		// mipLevels = 0 でフルミップチェーンを確保
		HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kGroundSize, kGroundSize, 1, 0);
		if (FAILED(hr)) {
			std::wprintf(L"  [ERROR] Initialize2D failed: 0x%08X\n", static_cast<unsigned>(hr));
			return false;
		}

		const size_t mipCount = image.GetMetadata().mipLevels;
		for (size_t mip = 0; mip < mipCount; ++mip) {
			const Image* img = image.GetImage(mip, 0, 0);
			int samples = SuperSampleCount(kGroundSize, static_cast<int>(img->width), 2, 8);
			FillGroundImage(*img, samples, true);
		}

		// BC1 で十分。コンクリはグラデーションが緩いのでブロックノイズが出ません。
		// 2048 BC1 + フルミップで約2.8MB（同じ絵を PNG で読むと RGBA8 展開で約22MB）
		return CompressAndSave(image, DXGI_FORMAT_BC1_UNORM_SRGB, outPath);
	}

	bool BuildSky(const wchar_t* outPath) {
		std::wprintf(L"[sky] generating cubemap %dx%d x6 ...\n", kSkyFace, kSkyFace);

		ScratchImage image;
		HRESULT hr = image.InitializeCube(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kSkyFace, kSkyFace, 1, 0);
		if (FAILED(hr)) {
			std::wprintf(L"  [ERROR] InitializeCube failed: 0x%08X\n", static_cast<unsigned>(hr));
			return false;
		}

		const size_t mipCount = image.GetMetadata().mipLevels;
		for (size_t face = 0; face < 6; ++face) {
			for (size_t mip = 0; mip < mipCount; ++mip) {
				const Image* img = image.GetImage(mip, face, 0);
				int samples = SuperSampleCount(kSkyFace, static_cast<int>(img->width), 3, 12);
				FillSkyImage(*img, static_cast<int>(face), samples, true);
			}
		}

		// 空は滑らかなグラデーションが主なので BC1 だとブロックノイズが目立ちます。BC7 を使います。
		// 512/面 BC7 + フルミップで約2.1MB（今の 1024 BC6H HDRI は 8.4MB）
		return CompressAndSave(image, DXGI_FORMAT_BC7_UNORM_SRGB, outPath);
	}

	bool BuildFieldRing(const std::wstring& directory) {
		std::wprintf(L"[field ring] generating ...\n");

		constexpr const char* kMaterialName = "FieldLimit";
		constexpr const char* kTextureFileName = "fieldLimit.dds";

		if (!WriteFieldRingObj(directory + L"fieldLimit.obj", "fieldLimit.mtl", kMaterialName)) { return false; }
		if (!WriteFieldRingMtl(directory + L"fieldLimit.mtl", kMaterialName, kTextureFileName)) { return false; }

		ScratchImage image;
		HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kRingTextureSize, kRingTextureSize, 1, 0);
		if (FAILED(hr)) {
			std::wprintf(L"  [ERROR] Initialize2D failed: 0x%08X\n", static_cast<unsigned>(hr));
			return false;
		}

		const size_t mipCount = image.GetMetadata().mipLevels;
		for (size_t mip = 0; mip < mipCount; ++mip) {
			const Image* img = image.GetImage(mip, 0, 0);
			int samples = SuperSampleCount(kRingTextureSize, static_cast<int>(img->width), 3, 12);
			FillFieldRingImage(*img, samples, true);
		}

		// 赤の滑らかなグラデーションが主なので BC1 だとブロックノイズが目立ちます。
		// 512 BC7 + フルミップで約0.34MB。
		return CompressAndSave(image, DXGI_FORMAT_BC7_UNORM_SRGB, (directory + L"fieldLimit.dds").c_str());
	}

	// ============================================================ 爆発のテクスチャ
	//
	// `Primitive` のリングに貼るので、**描くのは「円」ではなく「帯」**です。
	//     U = 円周方向（1周で 0→1）
	//     V = 0 が外周、1 が内周
	// ExplosionEffect は内径0でリングを作るので、V=1 が中心の一点に集まります。
	// つまり **帯の下端が中心、上端が外周** の放射プロファイルになります。
	// 円の絵を描くと円周方向に引き伸ばされて、渦のように見えます。
	//
	// 加算合成で `Particle2D.PS` が輝度からアルファを作るので、**黒＝透明**です。
	// アルファチャンネルは要りません。

	constexpr int kExplosionTextureWidth = 256;   // U（円周方向）
	constexpr int kExplosionTextureHeight = 128;  // V（外周→中心）

	/// 火球。中心が白熱して外へ向かって橙→暗赤へ落ち、縁がちぎれる。
	Vec3 FireballLinear(double u, double v) {
		// v=1 が中心なので、中心からの距離は 1-v
		double radius = 1.0 - v;

		// --- 縁のちぎれ ---
		// 真円のまま減衰させると、綺麗すぎて「膨らむ球」にしか見えません。
		// 円周方向のノイズで外周を凸凹させると炎に見えます。
		// u に整数周期のノイズを使うので、1周して必ず繋がります
		double edge = Fbm(u, 0.5, 4, 6, 4517U);
		double edgeNoise = (edge - 0.5) * 0.34;
		double shaped = radius * (1.0 + edgeNoise);

		// --- 放射方向の減衰 ---
		double core = 1.0 - SmoothStep(0.00, 0.42, shaped);   // 白熱した芯
		double body = 1.0 - SmoothStep(0.18, 0.86, shaped);   // 橙の本体
		double rim = 1.0 - SmoothStep(0.62, 1.00, shaped);    // 暗い縁

		// --- 内部の濃淡 ---
		// 一様に光らせると平らな円盤に見えるので、塊感を足す
		double clumps = Fbm(u, v, 4, 5, 8629U);
		double density = 0.72 + clumps * 0.56;

		Vec3 color{};
		color = color + SrgbColor(255, 246, 214) * (core * core * 1.15);
		color = color + SrgbColor(255, 138, 34) * (body * density * 0.95);
		color = color + SrgbColor(148, 34, 10) * (rim * density * 0.55);
		return color;
	}

	/// 衝撃波。細い明るい輪が1本あるだけ。中心側は空ける。
	Vec3 ShockLinear(double u, double v) {
		double radius = 1.0 - v;

		// 外周のすぐ内側に細い線を1本。中心は完全に空けて、
		// 火球と重なったときに真ん中が飽和しないようにする
		double ring = 1.0 - SmoothStep(0.0, 0.16, std::fabs(radius - 0.86));

		// 円周方向にわずかな濃淡。均一だと定規で引いた輪に見える
		double variation = 0.75 + Fbm(u, 0.5, 3, 8, 2711U) * 0.5;

		// 輪のすぐ内側へ引く尾。
		// **中心へ向かって弱くする**こと。逆にすると中身が塗り潰されて、
		// 衝撃波ではなく「縁のある円盤」になります
		double tail = SmoothStep(0.34, 0.86, radius) * (1.0 - SmoothStep(0.86, 1.00, radius)) * 0.10;

		Vec3 color{};
		color = color + SrgbColor(255, 236, 200) * (ring * ring * variation);
		color = color + SrgbColor(255, 150, 60) * tail;
		return color;
	}

	/// 膨張する球の表面。
	///
	/// **リングの「帯」とは張り方が違います。** 球のUVは緯度経度で、
	/// U が経度（1周で0→1）、V が上の極(0)〜下の極(1) の世界地図です。
	/// 極では横が一点に潰れるので、V=0 と V=1 の付近に細かい模様を置きません。
	///
	/// 加算・カリング無し・深度書き込み無しだと表と裏が同じだけ重なって明るさが均一になるので、
	/// **無地だと平らな円と区別がつきません。** 立体感はここの模様が担います。
	Vec3 BlastLinear(double u, double v) {
		// 経度方向は1周で必ず繋がる必要がある。u に整数周期のノイズを使う
		double cells = Fbm(u, v, 5, 6, 3319U);
		double fine = Fbm(u, v, 4, 14, 7127U);

		// 火のかたまり。しきい値で切ると縁が立って、炎の塊が並んで見える
		double clump = SmoothStep(0.42, 0.68, cells);
		double detail = SmoothStep(0.40, 0.72, fine);

		// 極の縮退を隠す。上下の端は横方向に潰れるので、模様を薄くして逃がす
		double poleFade = SmoothStep(0.0, 0.16, v) * (1.0 - SmoothStep(0.84, 1.0, v));

		// 塊の隙間を黒く残すのが肝。全面を光らせると、ただの明るい球になって
		// 回転もスケールも読めなくなる
		double body = clump * (0.55 + detail * 0.65) * (0.35 + poleFade * 0.65);
		double hot = clump * detail * poleFade;

		Vec3 color{};
		color = color + SrgbColor(255, 226, 170) * (hot * 0.85);
		color = color + SrgbColor(255, 122, 28) * (body * 0.90);
		color = color + SrgbColor(120, 26, 8) * (detail * poleFade * 0.30);
		return color;
	}

	void FillExplosionImage(const Image& img, Vec3(*shader)(double, double), int sampleCount) {
		const double invSamples = 1.0 / static_cast<double>(sampleCount * sampleCount);
		ParallelForRows(static_cast<int>(img.height), [&](int y) {
			uint8_t* row = img.pixels + static_cast<size_t>(y) * img.rowPitch;
			for (int x = 0; x < static_cast<int>(img.width); ++x) {
				Vec3 acc{};
				for (int sy = 0; sy < sampleCount; ++sy) {
					for (int sx = 0; sx < sampleCount; ++sx) {
						double u = (x + (sx + 0.5) / sampleCount) / static_cast<double>(img.width);
						double v = (y + (sy + 0.5) / sampleCount) / static_cast<double>(img.height);
						acc = acc + shader(u, v);
					}
				}
				// 無照明・加算合成なので、地面や空と同じ打ち消しをかける
				acc = ApplyOutputCompensation(acc * invSamples, kUnlitLightFactor, true);
				row[x * 4 + 0] = ToSrgb8(acc.x);
				row[x * 4 + 1] = ToSrgb8(acc.y);
				row[x * 4 + 2] = ToSrgb8(acc.z);
				// 黒いところが「何も足さない」を表すので、アルファは常に不透明
				row[x * 4 + 3] = 255;
			}
			});
	}

	// ============================================================ 確認用プレビュー
	//
	// DDS は目で確認しづらいので、同じ生成関数から PNG を書き出せるようにしておきます。
	// ゲームは PNG を読みません。パラメータを追い込むときの確認専用です。

	/// WIC は COM なので、プレビュー書き出しの前後で初期化と後始末が要ります。
	struct ComScope {
		HRESULT hr;
		ComScope() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
		~ComScope() { if (SUCCEEDED(hr)) { CoUninitialize(); } }
		ComScope(const ComScope&) = delete;
		ComScope& operator=(const ComScope&) = delete;
	};

	bool SavePreviewPng(const ScratchImage& image, const wchar_t* outPath) {
		HRESULT hr = SaveToWICFile(
			*image.GetImage(0, 0, 0), WIC_FLAGS_NONE, GetWICCodec(WIC_CODEC_PNG), outPath);
		if (FAILED(hr)) {
			std::wprintf(L"  [ERROR] SaveToWICFile failed: 0x%08X\n", static_cast<unsigned>(hr));
			return false;
		}
		std::wprintf(L"  -> %s\n", outPath);
		return true;
	}

	/// 地面タイルを 1 枚そのまま PNG に出します。
	bool PreviewGround(const wchar_t* outPath, int size) {
		ScratchImage image;
		if (FAILED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, size, size, 1, 1))) { return false; }
		FillGroundImage(*image.GetImage(0, 0, 0), 2, false);
		return SavePreviewPng(image, outPath);
	}

	/// 爆発のテクスチャを PNG で書き出します。
	/// DDS ではなく PNG なのは、**上書きして描き直せるようにする**ためです
	/// （他のエフェクト素材 sparkStreak.png / thrusterParticle.png と同じ扱い）。
	bool BuildExplosionTexture(const wchar_t* outPath, Vec3(*shader)(double, double)) {
		// **既にあるファイルは絶対に上書きしません。**
		// 爆発の絵は手で描き直す前提のものなので、地面や空を焼き直したいだけで
		// このツールを回したときに、描いた絵が消えると取り返しがつきません。
		// 作り直したいときは、対象のPNGを消してからもう一度実行してください。
		{
			std::ifstream existing(outPath);
			if (existing.good()) {
				std::wprintf(L"  -- skip (already exists, keeping your painted one): %s\n", outPath);
				return true;
			}
		}

		ScratchImage image;
		if (FAILED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
			kExplosionTextureWidth, kExplosionTextureHeight, 1, 1))) {
			return false;
		}
		FillExplosionImage(*image.GetImage(0, 0, 0), shader, 3);
		return SavePreviewPng(image, outPath);
	}

	/// <summary>
	/// 「帯 → リング」の対応が分かる見本を1枚に並べます。
	/// </summary>
	/// <remarks>
	/// 左に描いた帯、右にそれをリングへ貼った結果。
	/// 帯の**下端が中心・上端が外周**になることが、並べて見れば一目で分かります。
	/// </remarks>
	bool BuildExplosionReference(const wchar_t* outPath) {
		constexpr int kCell = 256;      // リング側の一辺
		constexpr int kStripW = 256;    // 帯の幅
		constexpr int kStripH = 128;    // 帯の高さ
		constexpr int kPad = 16;
		constexpr int kWidth = kPad * 3 + kStripW + kCell;
		constexpr int kHeight = kPad * 4 + kCell * 3;
		constexpr double kPi = 3.14159265358979323846;

		ScratchImage image;
		if (FAILED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth, kHeight, 1, 1))) {
			return false;
		}

		const Image* img = image.GetImage(0, 0, 0);
		// 上2つはリング（帯）、3つ目は球（緯度経度）。張り方が違うので描き分ける
		Vec3(*shaders[3])(double, double) = { FireballLinear, ShockLinear, BlastLinear };
		constexpr int kSphereSlot = 2;

		ParallelForRows(kHeight, [&](int y) {
			uint8_t* row = img->pixels + static_cast<size_t>(y) * img->rowPitch;
			for (int x = 0; x < kWidth; ++x) {
				// 背景。真っ黒だと「黒＝透明」が伝わらないので、うっすら市松を敷く
				bool checker = (((x / 16) + (y / 16)) % 2) == 0;
				Vec3 color = checker ? SrgbColor(26, 26, 30) : SrgbColor(20, 20, 24);

				for (int slot = 0; slot < 3; ++slot) {
					int top = kPad + slot * (kCell + kPad);

					// --- 左: 帯そのもの ---
					int stripTop = top + (kCell - kStripH) / 2;
					if (x >= kPad && x < kPad + kStripW && y >= stripTop && y < stripTop + kStripH) {
						double u = (x - kPad + 0.5) / kStripW;
						double v = (y - stripTop + 0.5) / kStripH;
						color = shaders[slot](u, v);
					}

					// 絵のどちら側が何になるかを色で示す。文字が置けないぶんここで伝える。
					// リング（帯）  : マゼンタ = 外周（V=0 / 上端）、シアン = 中心（V=1 / 下端）
					// 球（緯度経度）: マゼンタ = 上の極（V=0）、シアン = 下の極（V=1）
					constexpr int kMarker = 5;
					if (x >= kPad - kMarker && x < kPad + kStripW + kMarker) {
						if (y >= stripTop - kMarker && y < stripTop) {
							color = SrgbColor(255, 60, 200);
						} else if (y >= stripTop + kStripH && y < stripTop + kStripH + kMarker) {
							color = SrgbColor(60, 230, 255);
						}
					}

					// --- 右: リングへ貼った結果 ---
					int ringLeft = kPad * 2 + kStripW;
					if (x >= ringLeft && x < ringLeft + kCell && y >= top && y < top + kCell) {
						double px = ((x - ringLeft + 0.5) / kCell) * 2.0 - 1.0;
						double py = ((y - top + 0.5) / kCell) * 2.0 - 1.0;
						double radius = std::sqrt(px * px + py * py);

						if (slot == kSphereSlot) {
							// 球は「真横から見た絵」を作る。画面の (px, py) を球面へ戻して
							// 緯度経度を引くと、極が上下に来る本物の見え方になる
							if (radius <= 1.0) {
								double pz = std::sqrt((std::max)(0.0, 1.0 - radius * radius));
								double polar = std::acos(-py);                    // 0=上の極, π=下の極
								double azimuth = std::atan2(pz, px) / (2.0 * kPi); // 手前側の半球
								double v = polar / kPi;
								color = shaders[slot](azimuth - std::floor(azimuth), v);
							}
							// 極の印。上がマゼンタ、下がシアン
							if (radius <= 1.0 && py < -0.94) {
								color = SrgbColor(255, 60, 200);
							} else if (radius <= 1.0 && py > 0.94) {
								color = SrgbColor(60, 230, 255);
							}
						} else {
							if (radius <= 1.0) {
								// 内径0のリングなので、中心からの距離がそのまま 1-V
								double v = 1.0 - radius;
								double turn = std::atan2(py, px) / (2.0 * kPi) + 0.5;
								color = shaders[slot](turn, v);
							}

							// 帯の印と対応させる。マゼンタの輪 = 外周、シアンの点 = 中心
							if (radius > 0.965 && radius <= 1.0) {
								color = SrgbColor(255, 60, 200);
							} else if (radius < 0.035) {
								color = SrgbColor(60, 230, 255);
							}
						}
					}
				}

				color = ApplyOutputCompensation(color, kUnlitLightFactor, false);
				row[x * 4 + 0] = ToSrgb8(color.x);
				row[x * 4 + 1] = ToSrgb8(color.y);
				row[x * 4 + 2] = ToSrgb8(color.z);
				row[x * 4 + 3] = 255;
			}
			});

		return SavePreviewPng(image, outPath);
	}

	/// リングを真上から見た絵にして PNG に出します。
	/// テクスチャを平らなタイルのまま眺めても、実際に地面へ敷いたときの印象は分かりません。
	bool PreviewFieldRing(const wchar_t* outPath, int size) {
		constexpr double kPi = 3.14159265358979323846;

		ScratchImage image;
		if (FAILED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, size, size, 1, 1))) { return false; }

		const Image* img = image.GetImage(0, 0, 0);
		ParallelForRows(size, [&](int y) {
			uint8_t* row = img->pixels + static_cast<size_t>(y) * img->rowPitch;
			for (int x = 0; x < size; ++x) {
				Vec3 acc{};
				for (int sy = 0; sy < 2; ++sy) {
					for (int sx = 0; sx < 2; ++sx) {
						// 画面いっぱいにリングの外径が収まるように -1..1 へ写す
						double px = ((x + (sx + 0.5) / 2.0) / size) * 2.0 - 1.0;
						double pz = ((y + (sy + 0.5) / 2.0) / size) * 2.0 - 1.0;
						double radius = std::sqrt(px * px + pz * pz);
						if (radius < kRingInnerRatio || radius > 1.0) { continue; }

						double v = (radius - kRingInnerRatio) / (1.0 - kRingInnerRatio);
						double turn = std::atan2(pz, px) / (2.0 * kPi) + 0.5;
						double u = turn * kRingUvRepeat;
						acc = acc + FieldRingLinear(u - std::floor(u), v);
					}
				}
				acc = acc * 0.25;
				// 加算合成なので、実機と同じく地面の上に足された状態で見せる
				Vec3 ground = SrgbColor(104, 106, 110) * kGroundLightFactor;
				acc = acc + ground;

				row[x * 4 + 0] = ToSrgb8(acc.x);
				row[x * 4 + 1] = ToSrgb8(acc.y);
				row[x * 4 + 2] = ToSrgb8(acc.z);
				row[x * 4 + 3] = 255;
			}
			});

		return SavePreviewPng(image, outPath);
	}

	/// 空を正距円筒図法（equirectangular）に展開して PNG に出します。
	/// キューブの6面をバラで見るより、地平線の繋がりと雲の分布が一目で分かります。
	bool PreviewSky(const wchar_t* outPath, int width) {
		constexpr double kPi = 3.14159265358979323846;
		const int height = width / 2;

		ScratchImage image;
		if (FAILED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, 1, 1))) { return false; }

		const Image* img = image.GetImage(0, 0, 0);
		ParallelForRows(height, [&](int y) {
			uint8_t* row = img->pixels + static_cast<size_t>(y) * img->rowPitch;
			for (int x = 0; x < width; ++x) {
				Vec3 acc{};
				for (int sy = 0; sy < 2; ++sy) {
					for (int sx = 0; sx < 2; ++sx) {
						double s = (x + (sx + 0.5) / 2.0) / width;
						double t = (y + (sy + 0.5) / 2.0) / height;
						double phi = (s * 2.0 - 1.0) * kPi;      // 方位角
						double theta = (0.5 - t) * kPi;          // 仰角（上が +）
						double cosT = std::cos(theta);
						acc = acc + SkyLinear(Normalize({ cosT * std::cos(phi), std::sin(theta), cosT * std::sin(phi) }));
					}
				}
				acc = acc * 0.25;
				row[x * 4 + 0] = ToSrgb8(acc.x);
				row[x * 4 + 1] = ToSrgb8(acc.y);
				row[x * 4 + 2] = ToSrgb8(acc.z);
				row[x * 4 + 3] = 255;
			}
			});

		return SavePreviewPng(image, outPath);
	}

} // namespace

int wmain(int argc, wchar_t** argv) {
	ComScope com;

	// 引数: [出力ルート] [--preview <プレビュー出力先>]
	//   --preview を付けると DDS の代わりに確認用の PNG だけを書き出します。
	std::wstring root = L"resources";
	std::wstring previewDir;
	bool previewOnly = false;

	for (int i = 1; i < argc; ++i) {
		std::wstring arg = argv[i];
		if (arg == L"--preview") {
			previewOnly = true;
			if (i + 1 < argc) { previewDir = argv[++i]; }
		} else {
			root = arg;
		}
	}

	auto withSlash = [](std::wstring p) {
		if (!p.empty() && p.back() != L'\\' && p.back() != L'/') { p += L'\\'; }
		return p;
		};

	if (previewOnly) {
		previewDir = withSlash(previewDir.empty() ? L"." : previewDir);
		std::wprintf(L"[preview] writing png ...\n");
		bool ok = PreviewGround((previewDir + L"preview_ground.png").c_str(), 1024);
		ok = PreviewSky((previewDir + L"preview_sky.png").c_str(), 1600) && ok;
		ok = PreviewFieldRing((previewDir + L"preview_ring.png").c_str(), 1024) && ok;
		ok = BuildExplosionReference((previewDir + L"explosion_reference.png").c_str()) && ok;
		std::wprintf(ok ? L"done.\n" : L"FAILED\n");
		return ok ? 0 : 1;
	}

	root = withSlash(root);

	bool ok = true;
	ok = BuildGround((root + L"ground\\ground_concrete.dds").c_str()) && ok;
	ok = BuildSky((root + L"skybox\\sky_city.dds").c_str()) && ok;
	ok = BuildFieldRing(root + L"fieldLimit\\") && ok;

	// 爆発は PNG。上書きして描き直せるようにしておく（他のエフェクト素材と同じ扱い）
	std::wprintf(L"[explosion] generating png ...\n");
	ok = BuildExplosionTexture((root + L"effects\\explosionFireball.png").c_str(), FireballLinear) && ok;
	ok = BuildExplosionTexture((root + L"effects\\explosionShock.png").c_str(), ShockLinear) && ok;
	ok = BuildExplosionTexture((root + L"effects\\explosionBlast.png").c_str(), BlastLinear) && ok;

	if (!ok) {
		std::wprintf(L"FAILED\n");
		return 1;
	}
	std::wprintf(L"done.\n");
	return 0;
}
