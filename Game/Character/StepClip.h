#pragma once
#include <cmath>
#include <numbers>

/// <summary>
/// ステップのモーションを前後左右のどれにするか決めます。
/// </summary>
/// <remarks>
/// **基準はステップ中に機体が向いている先です。** ステップはロック対象のほうへ
/// 向き直るので（EXVSのステップ）、ロックがあればその方向を渡してください。
/// 踏み出す前の向きで測ると、相手に背を向けて逃げている最中の横ステップが
/// 前や後ろのモーションになり、見た目と入力が食い違います。
///
/// 判定を関数に切り出してあるのは、ここだけならモデルもモーションも要らずに
/// 検証できるからです（`tests/locomotion_test.cpp`）。
/// </remarks>
/// <param name="stepYaw">踏み出した方向（ワールド。atan2(x, z) で求めた角度）</param>
/// <param name="baseYaw">ステップ中に機体が向いている先</param>
/// <returns>クリップ名。モデルが持っていない場合の面倒は呼ぶ側で見ます</returns>
inline const char* SelectStepClip(float stepYaw, float baseYaw) {
	constexpr float kPi = std::numbers::pi_v<float>;

	float relative = stepYaw - baseYaw;
	while (relative > kPi) { relative -= kPi * 2.0f; }
	while (relative < -kPi) { relative += kPi * 2.0f; }

	// 前後を左右より狭くしていません。4方向を均等に90度ずつ持たせて、
	// 斜め入力がどちらへ倒れるかを予想しやすくしています
	float absolute = std::abs(relative);
	if (absolute <= kPi * 0.25f) {
		return "Step_F";
	}
	if (absolute >= kPi * 0.75f) {
		return "Step_B";
	}
	// yaw は +X 側へ増えるので、正なら機体から見て右
	return (relative > 0.0f) ? "Step_R" : "Step_L";
}
