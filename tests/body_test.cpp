// 機体同士の押し合いをゲーム抜きで走らせる検証用ハーネス。
// BodyCollision は描画にも Character にも依存していないので、これだけで回せる。
#include "Game/Battle/BodyCollision.h"
#include <cmath>
#include <cstdio>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

/// 押し出しを適用した後の水平距離
static float HorizontalDistance(const BodyCollisionEntry& a, const BodyCollisionEntry& b) {
	MyMath::Vector3 pa = a.position + a.push;
	MyMath::Vector3 pb = b.position + b.push;
	float dx = pa.x - pb.x;
	float dz = pa.z - pb.z;
	return std::sqrt(dx * dx + dz * dz);
}

static BodyCollisionEntry MakeBody(float x, float y, float z, bool movable = true) {
	BodyCollisionEntry entry;
	entry.position = { x, y, z };
	entry.isMovable = movable;
	return entry;
}

int main() {
	BodyCollisionParameters parameters;  // radius 3.0 / height 9.0 / pushRate 1.0 / iterations 2
	float minDistance = parameters.radius * 2.0f;

	std::printf("radius=%.1f height=%.1f pushRate=%.2f iterations=%d\n\n",
		parameters.radius, parameters.height, parameters.pushRate, parameters.iterations);

	// --- 1. 離れている2体は動かない ---
	{
		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(0.0f, 0.0f, 20.0f),
		};
		ResolveBodyOverlaps(bodies, parameters);
		Check(bodies[0].push.x == 0.0f && bodies[0].push.z == 0.0f, "離れていれば押されない");
		Check(bodies[1].push.x == 0.0f && bodies[1].push.z == 0.0f, "相手も押されない");
	}

	// --- 2. 重なった2体が離れる ---
	{
		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(0.0f, 0.0f, 2.0f),
		};
		ResolveBodyOverlaps(bodies, parameters);

		Check(HorizontalDistance(bodies[0], bodies[1]) > 1.999f, "重なっていたら離れる");
		Check(std::fabs(HorizontalDistance(bodies[0], bodies[1]) - minDistance) < 0.001f,
			"半径の合計ちょうどまで離れる");

		// 反対方向へ均等に分かれる
		Check(bodies[0].push.z < 0.0f && bodies[1].push.z > 0.0f, "互いに逆向きへ押し出される");
		Check(std::fabs(bodies[0].push.z + bodies[1].push.z) < 0.001f, "両方が半分ずつ負担する");

		// 押し出しは水平だけ。高さを動かすと着地判定が崩れる
		Check(bodies[0].push.y == 0.0f && bodies[1].push.y == 0.0f, "縦には押されない");
	}

	// --- 3. 高さが離れていればすれ違う ---
	{
		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(0.0f, parameters.height, 0.0f),
		};
		ResolveBodyOverlaps(bodies, parameters);
		Check(bodies[0].push.x == 0.0f && bodies[0].push.z == 0.0f, "真上に居る相手は押さない");

		// 境目の内側なら押す
		std::vector<BodyCollisionEntry> close = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(0.0f, parameters.height - 0.5f, 0.0f),
		};
		ResolveBodyOverlaps(close, parameters);
		Check(HorizontalDistance(close[0], close[1]) > 0.001f, "背丈の内側なら押し合う");
	}

	// --- 4. 完全に同じ座標でも必ず離れる ---
	{
		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(5.0f, 0.0f, 5.0f),
			MakeBody(5.0f, 0.0f, 5.0f),
		};
		ResolveBodyOverlaps(bodies, parameters);

		float distance = HorizontalDistance(bodies[0], bodies[1]);
		Check(distance > 0.001f, "完全に重なっていても0除算で止まらない");
		Check(std::fabs(distance - minDistance) < 0.001f, "半径の合計まで離れる");

		// 同じ入力なら同じ結果。毎フレーム向きが変わると震える
		std::vector<BodyCollisionEntry> again = {
			MakeBody(5.0f, 0.0f, 5.0f),
			MakeBody(5.0f, 0.0f, 5.0f),
		};
		ResolveBodyOverlaps(again, parameters);
		Check(again[0].push.x == bodies[0].push.x && again[0].push.z == bodies[0].push.z,
			"逃がす向きは毎回同じ（震えない）");
	}

	// --- 5. 片方が動けないなら、もう片方が全部背負う ---
	{
		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(0.0f, 0.0f, 0.0f, false),
			MakeBody(0.0f, 0.0f, 2.0f, true),
		};
		ResolveBodyOverlaps(bodies, parameters);

		Check(bodies[0].push.x == 0.0f && bodies[0].push.z == 0.0f, "動けない側は動かない");
		Check(std::fabs(HorizontalDistance(bodies[0], bodies[1]) - minDistance) < 0.001f,
			"それでも重なりは解消される");

		// 両方動けないなら何も起きない
		std::vector<BodyCollisionEntry> frozen = {
			MakeBody(0.0f, 0.0f, 0.0f, false),
			MakeBody(0.0f, 0.0f, 2.0f, false),
		};
		ResolveBodyOverlaps(frozen, parameters);
		Check(frozen[1].push.z == 0.0f, "両方動けなければ重なったまま");
	}

	// --- 6. 3体が団子でも重なりが残らない ---
	{
		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(1.0f, 0.0f, 0.5f),
			MakeBody(0.5f, 0.0f, 1.0f),
		};

		// 1回では解け切らないことがあるので、数フレームぶん回す
		for (int frame = 0; frame < 8; ++frame) {
			ResolveBodyOverlaps(bodies, parameters);
			for (BodyCollisionEntry& body : bodies) {
				body.position += body.push;
			}
		}

		bool separated = true;
		for (size_t i = 0; i < bodies.size(); ++i) {
			for (size_t j = i + 1; j < bodies.size(); ++j) {
				if (HorizontalDistance(bodies[i], bodies[j]) < minDistance - 0.01f) {
					separated = false;
				}
			}
		}
		Check(separated, "3体が団子でも数フレームで解ける");
	}

	// --- 7. 押し出しを切れる ---
	{
		BodyCollisionParameters off = parameters;
		off.pushRate = 0.0f;

		std::vector<BodyCollisionEntry> bodies = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(0.0f, 0.0f, 2.0f),
		};
		ResolveBodyOverlaps(bodies, off);
		Check(bodies[1].push.z == 0.0f, "pushRate 0 なら押さない");

		// 半分だけ解消する設定
		BodyCollisionParameters half = parameters;
		half.pushRate = 0.5f;
		half.iterations = 1;

		std::vector<BodyCollisionEntry> soft = {
			MakeBody(0.0f, 0.0f, 0.0f),
			MakeBody(0.0f, 0.0f, 2.0f),
		};
		ResolveBodyOverlaps(soft, half);
		float distance = HorizontalDistance(soft[0], soft[1]);
		Check(distance > 2.0f && distance < minDistance, "pushRate を下げると一度には離れ切らない");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
