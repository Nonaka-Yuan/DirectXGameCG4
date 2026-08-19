// 弾のすり抜け対策（線分判定）が本当に効いているかの検証。
// BulletManager は描画に依存するので、判定式と同じものをここで組み立てて比べる。
#include "Math/MyMath.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace MyMath;

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

/// BulletManager::DistanceSquaredToSegment と同じ式
static float DistanceSquaredToSegment(const Vector3& point, const Vector3& start, const Vector3& end) {
	Vector3 segment = end - start;
	float lengthSquared = Dot(segment, segment);
	if (lengthSquared <= 0.0001f) {
		Vector3 diff = point - start;
		return Dot(diff, diff);
	}
	float t = Dot(point - start, segment) / lengthSquared;
	t = std::clamp(t, 0.0f, 1.0f);
	Vector3 closest = start + segment * t;
	Vector3 diff = point - closest;
	return Dot(diff, diff);
}

int main() {
	// OO_Frame.json の実値
	const float bulletSpeed = 4.0f;
	const float bulletRadius = 0.6f;
	const float targetRadius = 3.0f;   // Character::kHitRadius
	const float combined = bulletRadius + targetRadius;

	const Vector3 target = { 0.0f, 5.0f, 0.0f };

	std::printf("bullet speed %.1f / frame, combined radius %.1f\n\n", bulletSpeed, combined);

	// --- 1. 点判定だと本当にすり抜けるのか（対策の必要性の確認） ---
	{
		// 対象の中心をちょうどまたぐように、前後に等距離で置く
		Vector3 previous = { 0.0f, 5.0f, -bulletSpeed * 0.5f };
		Vector3 current = { 0.0f, 5.0f, bulletSpeed * 0.5f };

		float pointDistance = Length(target - current);
		bool pointHits = pointDistance <= combined;

		float segmentDistanceSquared = DistanceSquaredToSegment(target, previous, current);
		bool segmentHits = segmentDistanceSquared <= combined * combined;

		Check(segmentHits, "線分判定なら中心をまたいだ弾も当たる");
		// この構図では点判定でも当たる（半径が速度より大きいため）。
		// 対策が効くのはもっと速い弾や小さい判定のときなので、そちらで確かめる
		Check(pointHits, "この速度・半径なら点判定でも当たる（現状の設定は余裕がある）");
	}

	// --- 2. 弾速を上げると点判定は破綻するが、線分判定は耐える ---
	{
		const float fastSpeed = 20.0f; // 高速な弾を想定
		Vector3 previous = { 0.0f, 5.0f, -fastSpeed * 0.5f };
		Vector3 current = { 0.0f, 5.0f, fastSpeed * 0.5f };

		bool pointHits = Length(target - current) <= combined;
		bool segmentHits = DistanceSquaredToSegment(target, previous, current) <= combined * combined;

		Check(!pointHits, "高速弾は点判定だとすり抜ける");
		Check(segmentHits, "線分判定なら高速弾でも当たる");
	}

	// --- 3. 外れているものは外れる ---
	{
		Vector3 previous = { 20.0f, 5.0f, -10.0f };
		Vector3 current = { 20.0f, 5.0f, 10.0f };
		bool segmentHits = DistanceSquaredToSegment(target, previous, current) <= combined * combined;
		Check(!segmentHits, "横を通り過ぎる弾は当たらない");
	}

	// --- 4. 線分の外側へは伸びない（手前で止まった弾が当たらない） ---
	{
		// 対象のはるか手前で止まっている線分
		Vector3 previous = { 0.0f, 5.0f, -100.0f };
		Vector3 current = { 0.0f, 5.0f, -50.0f };
		bool segmentHits = DistanceSquaredToSegment(target, previous, current) <= combined * combined;
		Check(!segmentHits, "対象まで届いていない弾は当たらない");
	}

	// --- 5. かすめる位置の境界 ---
	{
		Vector3 previous = { combined - 0.1f, 5.0f, -10.0f };
		Vector3 current = { combined - 0.1f, 5.0f, 10.0f };
		Check(DistanceSquaredToSegment(target, previous, current) <= combined * combined,
			"合計半径のわずか内側はかすって当たる");

		Vector3 previousOut = { combined + 0.1f, 5.0f, -10.0f };
		Vector3 currentOut = { combined + 0.1f, 5.0f, 10.0f };
		Check(DistanceSquaredToSegment(target, previousOut, currentOut) > combined * combined,
			"合計半径のわずか外側は当たらない");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
