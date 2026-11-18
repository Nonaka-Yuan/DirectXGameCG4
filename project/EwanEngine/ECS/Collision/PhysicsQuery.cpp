#include "PhysicsQuery.h"

#include <algorithm>
#include <cmath>

#include "ColliderComponent.h"
#include "ECS/World.h"

using MyMath::Vector3;

namespace EwanEngine::PhysicsQuery {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		// ===== 調べる層に入っているか =====
		bool LayerMatches(const std::vector<std::string>& layers, const std::string& layer) {
			if (layers.empty()) { return true; }
			return std::any_of(layers.begin(), layers.end(), [&](const std::string& l) { return l == "*" || l == layer; });
		}

		// ===== 調べる相手にするか =====
		/// <summary>判定に使える Collider か（無効な物・まだ判定していない物は当たらない）</summary>
		bool IsCandidate(const Entity& entity, const ColliderComponent& collider, const std::vector<std::string>& layers, EntityId ignore) {
			return entity.GetId() != ignore && collider.enabled && collider.runtime.hasShape && LayerMatches(layers, collider.layer);
		}
	}

	//=============================================================================
	// 光線と範囲の問い合わせ
	//=============================================================================


	// ===== 光線でいちばん近い物を探す =====
	bool Raycast(World& world, const Vector3& origin, const Vector3& direction, float maxDistance,
		const std::vector<std::string>& layers, EntityId ignore, RayHit& out) {
		const float length = std::sqrt(MyMath::Dot(direction, direction));
		if (length < 1e-6f || maxDistance < 0.0f) { return false; }
		const Vector3 unit = direction / length;

		bool found = false;
		float nearest = maxDistance;
		world.ForEach<ColliderComponent>([&](Entity& entity, ColliderComponent& collider) {
			if (!IsCandidate(entity, collider, layers, ignore)) { return; }
			Physics::RayContact contact;
			if (!Physics::Raycast(collider.runtime.shape, origin, unit, nearest, contact)) { return; }
			// 同じ距離なら先のものを残す（作った順で決まる）
			if (found && contact.distance >= nearest) { return; }
			found = true;
			nearest = contact.distance;
			out.entity = entity.GetId();
			out.point = origin + unit * contact.distance;
			out.normal = contact.normal;
			out.distance = contact.distance;
		});
		return found;
	}

	// ===== 球に重なっている物を集める =====
	std::vector<EntityId> OverlapSphere(World& world, const Vector3& center, float radius,
		const std::vector<std::string>& layers, EntityId ignore) {
		std::vector<EntityId> result;
		if (radius < 0.0f) { return result; }
		Physics::Shape sphere;
		sphere.kind = Physics::Shape::Kind::Capsule;
		sphere.a = sphere.b = center;
		sphere.radius = radius;
		const MyMath::AABB bounds = Physics::Bounds(sphere);
		world.ForEach<ColliderComponent>([&](Entity& entity, ColliderComponent& collider) {
			if (!IsCandidate(entity, collider, layers, ignore)) { return; }
			if (!Physics::Overlaps(bounds, Physics::Bounds(collider.runtime.shape))) { return; }
			Physics::Contact contact;
			if (Physics::Intersect(sphere, collider.runtime.shape, contact)) { result.push_back(entity.GetId()); }
		});
		return result;
	}
}
