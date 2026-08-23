#include "BodyCollision.h"
#include <cmath>

using namespace MyMath;

namespace {
	/// <summary>これ未満の水平距離は「完全に重なっている」として扱います</summary>
	constexpr float kOverlapEpsilon = 0.0001f;

	/// <summary>
	/// 完全に重なった2体を逃がす向き。
	/// </summary>
	/// <remarks>
	/// 添字から決めるので**毎フレーム同じ向きになります**。乱数や時刻で決めると、
	/// 重なっている間ずっと押し出しの向きが変わり続けて震えます。
	/// 黄金角で散らしているのは、3体以上が同じ点に居ても同じ方向へ並ばないためです。
	/// </remarks>
	Vector3 FallbackDirection(size_t index) {
		float angle = static_cast<float>(index) * 2.39996323f;
		return { std::cos(angle), 0.0f, std::sin(angle) };
	}
}

void ResolveBodyOverlaps(std::vector<BodyCollisionEntry>& bodies, const BodyCollisionParameters& parameters) {
	for (BodyCollisionEntry& body : bodies) {
		body.push = { 0.0f, 0.0f, 0.0f };
	}

	if (bodies.size() < 2 || parameters.radius <= 0.0f) {
		return;
	}

	float minDistance = parameters.radius * 2.0f;
	float minDistanceSq = minDistance * minDistance;
	int iterations = (parameters.iterations > 0) ? parameters.iterations : 1;

	for (int iteration = 0; iteration < iterations; ++iteration) {
		for (size_t i = 0; i < bodies.size(); ++i) {
			for (size_t j = i + 1; j < bodies.size(); ++j) {
				BodyCollisionEntry& a = bodies[i];
				BodyCollisionEntry& b = bodies[j];

				if (!a.isMovable && !b.isMovable) {
					continue;
				}

				// 反復の途中経過を見るために、ここまでの押し出しを含めた位置で測る
				Vector3 positionA = a.position + a.push;
				Vector3 positionB = b.position + b.push;

				// 高さが離れていればすれ違う（円柱判定）
				if (std::abs(positionA.y - positionB.y) >= parameters.height) {
					continue;
				}

				float deltaX = positionA.x - positionB.x;
				float deltaZ = positionA.z - positionB.z;
				float distanceSq = deltaX * deltaX + deltaZ * deltaZ;
				if (distanceSq >= minDistanceSq) {
					continue;
				}

				Vector3 direction{};
				float overlap = 0.0f;
				if (distanceSq < kOverlapEpsilon * kOverlapEpsilon) {
					// 完全に重なっている。向きが決まらないので添字から決め打ちで逃がす
					direction = FallbackDirection(i);
					overlap = minDistance;
				} else {
					float distance = std::sqrt(distanceSq);
					direction = { deltaX / distance, 0.0f, deltaZ / distance };
					overlap = minDistance - distance;
				}

				// 両方動けるなら半分ずつ引き受ける。片方が動けないなら全部もう片方が背負う
				float correction = overlap * parameters.pushRate;
				float shareA = (a.isMovable && b.isMovable) ? 0.5f : (a.isMovable ? 1.0f : 0.0f);
				float shareB = (a.isMovable && b.isMovable) ? 0.5f : (b.isMovable ? 1.0f : 0.0f);

				a.push += direction * (correction * shareA);
				b.push -= direction * (correction * shareB);
			}
		}
	}
}
