#pragma once
#include <string>
#include <vector>

#include "ECS/Entity.h"
#include "Math/MyMath.h"

/// Collider に問い合わせる（光線・範囲）。C# の `Physics` と窓口の `physics.*` の中身。
///
/// 見るのは**前の Collision の形**（`runtime.shape`）。Behaviours には当たり（`OnHit*`）と同じ時点の世界が見えるので、
/// 同じ入力なら同じ結果になる。`enabled` が false の物と、まだ一度も判定していない物は当たらない。

namespace EwanEngine {
	class World;
}

namespace EwanEngine::PhysicsQuery {

	struct RayHit {
		EntityId entity = kInvalidEntity;
		MyMath::Vector3 point = { 0.0f, 0.0f, 0.0f };
		/// <summary>当たった面の外向き（長さ1）</summary>
		MyMath::Vector3 normal = { 0.0f, 1.0f, 0.0f };
		float distance = 0.0f;
	};

	/// <summary>
	/// いちばん近い当たり（同じ距離なら作った順の先）。`direction` は長さ1でなくてよい（0 なら当たらない）。
	/// </summary>
	/// <param name="layers">調べる層。空か "*" で全部</param>
	/// <param name="ignore">除く物（自分）。無ければ kInvalidEntity</param>
	bool Raycast(World& world, const MyMath::Vector3& origin, const MyMath::Vector3& direction, float maxDistance,
		const std::vector<std::string>& layers, EntityId ignore, RayHit& out);

	/// <summary>球に重なっている物（作った順）</summary>
	std::vector<EntityId> OverlapSphere(World& world, const MyMath::Vector3& center, float radius,
		const std::vector<std::string>& layers, EntityId ignore);
}
