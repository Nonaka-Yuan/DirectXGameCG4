#include "CollisionFunction.h"

#include <array>
#include <cmath>
#include <algorithm>
#include <limits>

using namespace MyMath;

//=============================================================================
// 球と平面
//=============================================================================


// ===== 球と球 =====
bool CollisionFunction::IsCollisionSphereToSphere(const Sphere& s1, const Sphere& s2) {
	Vector3 centerDiff = s2.center - s1.center;
	float distance = Length(centerDiff);
	float radiusSum = s1.radius + s2.radius;

	if (distance <= radiusSum) {
		return true;
	}
	return false;
}

// ===== 平面と球 =====
bool CollisionFunction::IsCollisionPlaneToSphere(const Sphere& sphere, const Plane& plane) {
	float distance = Dot(plane.normal, sphere.center) - plane.distance;

	if (std::abs(distance) <= sphere.radius) {
		return true;
	}
	return false;
}

// ===== 平面と線分 =====
bool CollisionFunction::IsCollisionPlaneToSegment(const Segment& segment, const Plane& plane) {
	float dot = Dot(plane.normal, segment.diff);

	// 垂直の場合衝突していない
	if (dot == 0.0f) {
		return false;
	}

	float t = (plane.distance - Dot(segment.origin, plane.normal)) / dot;

	if (t >= 0.0f && t <= 1.0f) {
		return true;
	}
	return false;
}

// ===== 平面と半直線 =====
bool CollisionFunction::IsCollisionPlaneToRay(const Ray& ray, const Plane& plane) {
	float dot = Dot(plane.normal, ray.diff);

	if (dot == 0.0f) {
		return false;
	}

	float t = (plane.distance - Dot(ray.origin, plane.normal)) / dot;

	if (t >= 0.0f) {
		return true;
	}
	return false;
}

// ===== 平面と直線 =====
bool CollisionFunction::IsCollisionPlaneToLine(const Line& line, const Plane& plane) {
	float dot = Dot(plane.normal, line.diff);

	if (dot == 0.0f) {
		return false;
	}
	return true;
}

//=============================================================================
// 三角形
//=============================================================================


// ===== 三角形と線分 =====
bool CollisionFunction::IsCollisionTriangleToSegment(const Triangle& triangle, const Segment& segment) {
	// --- 三角形の平面と線分が交わる点 ---
	Vector3 v1 = triangle.vertices[1] - triangle.vertices[0];
	Vector3 v2 = triangle.vertices[2] - triangle.vertices[1];
	Vector3 normal = Normalize(Cross(v1, v2));

	float distance = Dot(normal, triangle.vertices[0]);
	float dot = Dot(normal, segment.diff);

	if (std::abs(dot) < 1e-6f) {
		return false;
	}

	float t = (distance - Dot(normal, segment.origin)) / dot;

	if (t < 0.0f || t > 1.0f) {
		return false;
	}

	Vector3 p = segment.origin + t * segment.diff; // 平面との交点

	// --- 交点が三角形の内側か ---
	// 各辺と「辺の始点 → 交点」の外積が、どれも法線と同じ向きなら内側
	Vector3 v01 = triangle.vertices[1] - triangle.vertices[0];
	Vector3 v1p = p - triangle.vertices[1];
	Vector3 cross01 = Cross(v01, v1p);

	Vector3 v12 = triangle.vertices[2] - triangle.vertices[1];
	Vector3 v2p = p - triangle.vertices[2];
	Vector3 cross12 = Cross(v12, v2p);

	Vector3 v20 = triangle.vertices[0] - triangle.vertices[2];
	Vector3 v0p = p - triangle.vertices[0];
	Vector3 cross20 = Cross(v20, v0p);

	if (Dot(cross01, normal) >= 0.0f &&
		Dot(cross12, normal) >= 0.0f &&
		Dot(cross20, normal) >= 0.0f) {
		return true;
	}

	return false;
}

//=============================================================================
// AABB
//=============================================================================


// ===== AABB と点 =====
bool CollisionFunction::IsCollisionAABBToPoint(const AABB& aabb, const Vector3& point) {
	// 点がAABBの最小値〜最大値の間に収まっているか判定
	if (point.x >= aabb.min.x && point.x <= aabb.max.x &&
		point.y >= aabb.min.y && point.y <= aabb.max.y &&
		point.z >= aabb.min.z && point.z <= aabb.max.z) {
		return true;
	}
	return false;
}

// ===== AABB と AABB =====
bool CollisionFunction::IsCollisionAABBToAABB(const AABB& aabb1, const AABB& aabb2) {
	if ((aabb1.min.x <= aabb2.max.x && aabb1.max.x >= aabb2.min.x) &&
		(aabb1.min.y <= aabb2.max.y && aabb1.max.y >= aabb2.min.y) &&
		(aabb1.min.z <= aabb2.max.z && aabb1.max.z >= aabb2.min.z)) {
		return true;
	}
	return false;
}

// ===== AABB と球 =====
bool CollisionFunction::IsCollisionAABBToSphere(const AABB& aabb, const Sphere& sphere) {
	Vector3 closestPoint{
		std::clamp(sphere.center.x, aabb.min.x, aabb.max.x),
		std::clamp(sphere.center.y, aabb.min.y, aabb.max.y),
		std::clamp(sphere.center.z, aabb.min.z, aabb.max.z)
	};

	// 箱の中で球の中心に一番近い点までの距離
	float distance = Length(closestPoint - sphere.center);

	if (distance <= sphere.radius) {
		return true;
	}
	return false;
}

// ===== AABB と線分 =====
bool CollisionFunction::IsCollisionAABBToSegment(const AABB& aabb, const Segment& segment) {
	// 軸ごとに「箱の板の間に入っている t の範囲」を求め、3軸の範囲が重なり、それが線分（t = 0〜1）にかかっていれば当たり（スラブ法）
	float tNearX, tFarX, tNearY, tFarY, tNearZ, tFarZ;
	const float epsilon = 1e-6f;

	// --- X軸 ---
	if (std::abs(segment.diff.x) < epsilon) {
		if (segment.origin.x < aabb.min.x || segment.origin.x > aabb.max.x) return false;
		tNearX = -std::numeric_limits<float>::infinity();
		tFarX = std::numeric_limits<float>::infinity();
	} else {
		tNearX = (aabb.min.x - segment.origin.x) / segment.diff.x;
		tFarX = (aabb.max.x - segment.origin.x) / segment.diff.x;
	}
	if (tNearX > tFarX) std::swap(tNearX, tFarX);

	// --- Y軸 ---
	if (std::abs(segment.diff.y) < epsilon) {
		if (segment.origin.y < aabb.min.y || segment.origin.y > aabb.max.y) return false;
		tNearY = -std::numeric_limits<float>::infinity();
		tFarY = std::numeric_limits<float>::infinity();
	} else {
		tNearY = (aabb.min.y - segment.origin.y) / segment.diff.y;
		tFarY = (aabb.max.y - segment.origin.y) / segment.diff.y;
	}
	if (tNearY > tFarY) std::swap(tNearY, tFarY);

	// --- Z軸 ---
	if (std::abs(segment.diff.z) < epsilon) {
		if (segment.origin.z < aabb.min.z || segment.origin.z > aabb.max.z) return false;
		tNearZ = -std::numeric_limits<float>::infinity();
		tFarZ = std::numeric_limits<float>::infinity();
	} else {
		tNearZ = (aabb.min.z - segment.origin.z) / segment.diff.z;
		tFarZ = (aabb.max.z - segment.origin.z) / segment.diff.z;
	}
	if (tNearZ > tFarZ) std::swap(tNearZ, tFarZ);

	// --- 3軸の範囲の重なり ---
	float tmin = (std::max)({ tNearX, tNearY, tNearZ });
	float tmax = (std::min)({ tFarX, tFarY, tFarZ });

	if (tmin <= tmax && tmax >= 0.0f && tmin <= 1.0f) {
		return true;
	}
	return false;
}

//=============================================================================
// OBB
//=============================================================================


// ===== OBB と OBB（分離軸定理） =====
bool CollisionFunction::IsCollisionOBBToOBB(const OBB& obb1, const OBB& obb2) {
	Vector3 t = obb2.center - obb1.center;

	// --- 調べる軸（面の法線 3+3 本と、辺どうしの外積 9 本） ---
	std::array<Vector3, 15> axes;
	axes[0] = obb1.orientations[0];
	axes[1] = obb1.orientations[1];
	axes[2] = obb1.orientations[2];
	axes[3] = obb2.orientations[0];
	axes[4] = obb2.orientations[1];
	axes[5] = obb2.orientations[2];

	int index = 6;
	for (int i = 0; i < 3; ++i) {
		for (int j = 0; j < 3; ++j) {
			axes[index++] = Cross(obb1.orientations[i], obb2.orientations[j]);
		}
	}

	// --- どれか1本の軸で影が離れていれば当たっていない ---
	for (const Vector3& candidate : axes) {
		if (Length(candidate) < 1e-5f) continue; // 平行な辺どうしの外積（長さ 0）は軸にならない

		Vector3 axis = Normalize(candidate);

		float r1 = obb1.size.x * std::abs(Dot(obb1.orientations[0], axis)) +
			obb1.size.y * std::abs(Dot(obb1.orientations[1], axis)) +
			obb1.size.z * std::abs(Dot(obb1.orientations[2], axis));

		float r2 = obb2.size.x * std::abs(Dot(obb2.orientations[0], axis)) +
			obb2.size.y * std::abs(Dot(obb2.orientations[1], axis)) +
			obb2.size.z * std::abs(Dot(obb2.orientations[2], axis));

		float distance = std::abs(Dot(t, axis));

		if (distance > r1 + r2) {
			return false;
		}
	}

	return true;
}

// ===== OBB と球 =====
bool CollisionFunction::IsCollisionOBBToSphere(const OBB& obb, const Sphere& sphere) {
	// 球の中心を OBB の中から見た位置に直し、AABB と球の判定に持ち込む
	Matrix4x4 obbWorldMatrix = {
		obb.orientations[0].x, obb.orientations[0].y, obb.orientations[0].z, 0.0f,
		obb.orientations[1].x, obb.orientations[1].y, obb.orientations[1].z, 0.0f,
		obb.orientations[2].x, obb.orientations[2].y, obb.orientations[2].z, 0.0f,
		obb.center.x,          obb.center.y,          obb.center.z,          1.0f
	};

	Matrix4x4 obbInverse = Inverse(obbWorldMatrix);
	Vector3 centerInOBBLocalSpace = TransformVectorByMatrix(sphere.center, obbInverse);

	AABB localAABB;
	localAABB.min = -obb.size;
	localAABB.max = obb.size;

	Sphere sphereOBBLocal;
	sphereOBBLocal.center = centerInOBBLocalSpace;
	sphereOBBLocal.radius = sphere.radius;

	return IsCollisionAABBToSphere(localAABB, sphereOBBLocal);
}

// ===== OBB と線分 =====
bool CollisionFunction::IsCollisionOBBToSegment(const OBB& obb, const Segment& segment) {
	// 線分の両端を OBB の中から見た位置に直し、AABB と線分の判定に持ち込む
	Matrix4x4 obbWorldMatrix = {
		obb.orientations[0].x, obb.orientations[0].y, obb.orientations[0].z, 0.0f,
		obb.orientations[1].x, obb.orientations[1].y, obb.orientations[1].z, 0.0f,
		obb.orientations[2].x, obb.orientations[2].y, obb.orientations[2].z, 0.0f,
		obb.center.x,          obb.center.y,          obb.center.z,          1.0f
	};

	Matrix4x4 obbInverse = Inverse(obbWorldMatrix);

	Vector3 localOrigin = TransformVectorByMatrix(segment.origin, obbInverse);
	Vector3 localEnd = TransformVectorByMatrix(segment.origin + segment.diff, obbInverse);

	AABB localAABB;
	localAABB.min = { -obb.size.x, -obb.size.y, -obb.size.z };
	localAABB.max = { obb.size.x,  obb.size.y,  obb.size.z };

	Segment LocalLine;
	LocalLine.origin = localOrigin;
	LocalLine.diff = localEnd - localOrigin;

	return IsCollisionAABBToSegment(localAABB, LocalLine);
}