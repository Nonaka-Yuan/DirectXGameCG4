// フィールド制限をゲーム抜きで走らせる検証用ハーネス。
// FieldBounds は描画にも Character にも依存していないので、これだけで回せる。
#include "Game/Battle/FieldBounds.h"
#include <cmath>
#include <cstdio>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

static bool Near(float a, float b, float tolerance = 0.01f) {
	return std::fabs(a - b) <= tolerance;
}

/// 中心からの水平距離
static float Horizontal(const MyMath::Vector3& v) {
	return std::sqrt(v.x * v.x + v.z * v.z);
}

/// 押し戻しを適用した後の位置
static MyMath::Vector3 Apply(const MyMath::Vector3& position, const FieldBoundsResult& result) {
	return position + result.push;
}

int main() {
	FieldBoundsParameters parameters; // radius 220 / characterRadius 3 / warnMargin 45
	const float stop = parameters.radius - parameters.characterRadius; // 217

	std::printf("radius=%.1f characterRadius=%.1f warnMargin=%.1f (stop at %.1f)\n\n",
		parameters.radius, parameters.characterRadius, parameters.warnMargin, stop);

	// --- 1. 十分内側では何も起きない ---
	{
		MyMath::Vector3 position = { 10.0f, 0.0f, 20.0f };
		FieldBoundsResult result = ResolveFieldBounds(position, parameters);
		Check(result.push.x == 0.0f && result.push.z == 0.0f, "内側なら押し戻されない");
		Check(!result.touching, "内側なら接触していない");
		Check(result.proximity == 0.0f, "内側なら proximity は0");
	}

	// --- 2. 高さは判定に関係しない ---
	{
		MyMath::Vector3 low = { 300.0f, 0.0f, 0.0f };
		MyMath::Vector3 high = { 300.0f, 80.0f, 0.0f };
		FieldBoundsResult lowResult = ResolveFieldBounds(low, parameters);
		FieldBoundsResult highResult = ResolveFieldBounds(high, parameters);
		Check(lowResult.touching && highResult.touching, "飛んでいても制限にかかる");
		Check(Near(lowResult.push.x, highResult.push.x), "押し戻し量は高さで変わらない");
		Check(highResult.push.y == 0.0f, "押し戻しは水平のみ（高さを動かさない）");
	}

	// --- 3. はみ出したら体の外側が制限に触れる位置まで戻る ---
	{
		MyMath::Vector3 position = { 400.0f, 0.0f, 0.0f };
		FieldBoundsResult result = ResolveFieldBounds(position, parameters);
		Check(result.touching, "外に出ていれば接触扱い");
		Check(Near(Horizontal(Apply(position, result)), stop), "機体の太さぶん内側で止まる");
		Check(result.proximity == 1.0f, "接触中の proximity は1");
	}

	// --- 4. 斜め方向でも中心へ戻る ---
	{
		MyMath::Vector3 position = { 300.0f, 0.0f, -300.0f };
		FieldBoundsResult result = ResolveFieldBounds(position, parameters);
		MyMath::Vector3 pushed = Apply(position, result);
		Check(Near(Horizontal(pushed), stop), "斜めでも同じ距離まで戻る");
		Check(pushed.x > 0.0f && pushed.z < 0.0f, "元いた方角は保たれる（真ん中に飛ばされない）");
	}

	// --- 5. 法線は中心を向く ---
	{
		MyMath::Vector3 position = { 400.0f, 0.0f, 0.0f };
		FieldBoundsResult result = ResolveFieldBounds(position, parameters);
		Check(Near(result.normal.x, -1.0f), "+X側にいるなら法線は -X");
		Check(Near(result.normal.y, 0.0f) && Near(result.normal.z, 0.0f), "法線は水平");
		Check(Near(std::sqrt(result.normal.x * result.normal.x + result.normal.z * result.normal.z), 1.0f),
			"法線は単位ベクトル");
	}

	// --- 6. 中心にぴったり重なっても壊れない（0除算） ---
	{
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		FieldBoundsResult result = ResolveFieldBounds(position, parameters);
		Check(!result.touching, "中心は接触しない");
		Check(result.push.x == 0.0f && result.push.z == 0.0f, "中心では押し戻さない");
		Check(std::isfinite(result.normal.x) && std::isfinite(result.normal.z), "法線がNaNにならない");
	}

	// --- 7. 警告帯が手前から立ち上がる ---
	{
		// 帯の外側ぎりぎり
		FieldBoundsResult outside = ResolveFieldBounds({ stop - parameters.warnMargin - 1.0f, 0.0f, 0.0f }, parameters);
		Check(outside.proximity == 0.0f, "警告帯の手前では proximity は0のまま");

		// 帯のちょうど真ん中
		FieldBoundsResult middle = ResolveFieldBounds({ stop - parameters.warnMargin * 0.5f, 0.0f, 0.0f }, parameters);
		Check(Near(middle.proximity, 0.5f), "帯の中央で proximity は約0.5");

		// 止まる位置
		FieldBoundsResult edge = ResolveFieldBounds({ stop, 0.0f, 0.0f }, parameters);
		Check(Near(edge.proximity, 1.0f), "止まる位置で proximity は1");

		Check(!middle.touching, "警告帯にいるだけでは押し戻されない");
	}

	// --- 8. 近づくほど proximity は単調に増える ---
	{
		float previous = -1.0f;
		bool monotonic = true;
		for (int i = 0; i <= 20; ++i) {
			float distance = stop * (static_cast<float>(i) / 20.0f);
			float proximity = ResolveFieldBounds({ distance, 0.0f, 0.0f }, parameters).proximity;
			if (proximity < previous - 0.0001f) { monotonic = false; }
			previous = proximity;
		}
		Check(monotonic, "外へ向かうほど proximity は下がらない");
	}

	// --- 9. 中心をずらしても同じように効く ---
	{
		FieldBoundsParameters moved = parameters;
		moved.center = { 1000.0f, 0.0f, -500.0f };

		FieldBoundsResult inside = ResolveFieldBounds(moved.center, moved);
		Check(!inside.touching, "ずらした中心も内側扱い");

		MyMath::Vector3 outside = { 1000.0f + 400.0f, 0.0f, -500.0f };
		FieldBoundsResult result = ResolveFieldBounds(outside, moved);
		Check(result.touching, "ずらした中心から見て外なら接触");
		MyMath::Vector3 pushed = Apply(outside, result);
		float distance = std::sqrt(
			(pushed.x - moved.center.x) * (pushed.x - moved.center.x) +
			(pushed.z - moved.center.z) * (pushed.z - moved.center.z));
		Check(Near(distance, stop), "ずらした中心からの距離で止まる");
	}

	// --- 10. 1フレームで解決しきる（押し戻した後は接触しない） ---
	{
		MyMath::Vector3 position = { 400.0f, 0.0f, 120.0f };
		FieldBoundsResult first = ResolveFieldBounds(position, parameters);
		Check(first.touching, "（前提）はみ出している");

		FieldBoundsResult second = ResolveFieldBounds(Apply(position, first), parameters);
		Check(!second.touching, "押し戻した位置は次のフレームで接触しない（振動しない）");
	}

	// --- 11. 弾は太さの猶予なしで、リングを越えたら外 ---
	{
		Check(!IsOutsideField({ parameters.radius - 1.0f, 0.0f, 0.0f }, parameters), "リングの内側の弾は残る");
		Check(IsOutsideField({ parameters.radius + 1.0f, 0.0f, 0.0f }, parameters), "リングの外の弾は消える");

		// 機体は characterRadius ぶん内側で止まるので、機体が止まる位置に弾があっても消えない
		Check(!IsOutsideField({ stop, 0.0f, 0.0f }, parameters), "機体が止まる位置ではまだ消えない");

		Check(!IsOutsideField({ 0.0f, 500.0f, 0.0f }, parameters), "高く飛んでいる弾は高さでは消えない");
	}

	// --- 12. characterRadius を0にすると中心が制限に乗る ---
	{
		FieldBoundsParameters thin = parameters;
		thin.characterRadius = 0.0f;
		MyMath::Vector3 position = { 400.0f, 0.0f, 0.0f };
		FieldBoundsResult result = ResolveFieldBounds(position, thin);
		Check(Near(Horizontal(Apply(position, result)), thin.radius), "太さ0なら半径ちょうどで止まる");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed == 0 ? 0 : 1;
}
