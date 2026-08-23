#include "FieldBounds.h"

#include <algorithm>
#include <cmath>

using namespace MyMath;

namespace {
	/// 中心にぴったり重なっているときに方向を出そうとして 0 除算するのを避けるための下限
	constexpr float kDistanceEpsilon = 1e-4f;

	/// 中心からの水平距離と、外向きの単位ベクトル
	struct HorizontalOffset {
		float distance = 0.0f;
		Vector3 outward{ 0.0f, 0.0f, 0.0f };
		bool hasDirection = false;
	};

	HorizontalOffset MeasureHorizontal(const Vector3& position, const Vector3& center) {
		HorizontalOffset result;

		// 高さは見ない。飛んでいても真上から見た位置だけで判定します
		Vector3 offset = position - center;
		offset.y = 0.0f;

		result.distance = std::sqrt(offset.x * offset.x + offset.z * offset.z);
		if (result.distance > kDistanceEpsilon) {
			result.outward = offset * (1.0f / result.distance);
			result.hasDirection = true;
		}
		return result;
	}

	/// 機体の体の分だけ内側に寄せた、実際に止まる距離
	float StopDistance(const FieldBoundsParameters& parameters) {
		return (std::max)(0.0f, parameters.radius - parameters.characterRadius);
	}
}

FieldBoundsResult ResolveFieldBounds(const Vector3& position, const FieldBoundsParameters& parameters) {
	FieldBoundsResult result;

	const HorizontalOffset offset = MeasureHorizontal(position, parameters.center);

	// 中心に重なっている＝一番安全な場所。押す必要も向きも無いのでそのまま返す
	if (!offset.hasDirection) {
		return result;
	}

	const float stopDistance = StopDistance(parameters);
	result.normal = offset.outward * -1.0f;

	// --- はみ出している ---
	if (offset.distance > stopDistance) {
		// 内向きに、はみ出した分だけ戻す
		result.push = offset.outward * (stopDistance - offset.distance);
		result.proximity = 1.0f;
		result.touching = true;
		return result;
	}

	// --- 警告帯の中 ---
	if (parameters.warnMargin > 0.0f) {
		const float warnStart = stopDistance - parameters.warnMargin;
		const float t = (offset.distance - warnStart) / parameters.warnMargin;
		result.proximity = std::clamp(t, 0.0f, 1.0f);
	}

	return result;
}

bool IsOutsideField(const Vector3& position, const FieldBoundsParameters& parameters) {
	const HorizontalOffset offset = MeasureHorizontal(position, parameters.center);
	// 弾には太さの猶予を与えない。リングを越えた瞬間に消す
	return offset.distance > parameters.radius;
}
