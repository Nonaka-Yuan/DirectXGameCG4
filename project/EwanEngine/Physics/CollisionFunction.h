#pragma once
#include "Math/MyMath.h"

/// <summary>
/// 各種3D形状同士の衝突判定（交差判定）を行う静的関数ライブラリクラス
/// </summary>
class CollisionFunction {
public:
	// --- 球と平面 ---
	/// <summary>
	/// 球（Sphere）同士の衝突判定
	/// </summary>
	static bool IsCollisionSphereToSphere(const MyMath::Sphere& s1, const MyMath::Sphere& s2);

	/// <summary>
	/// 無限平面（Plane）と球（Sphere）の衝突判定
	/// </summary>
	static bool IsCollisionPlaneToSphere(const MyMath::Sphere& sphere, const MyMath::Plane& plane);

	/// <summary>
	/// 無限平面（Plane）と線分（Segment）の衝突判定
	/// </summary>
	static bool IsCollisionPlaneToSegment(const MyMath::Segment& segment, const MyMath::Plane& plane);

	/// <summary>
	/// 無限平面（Plane）と半直線（Ray）の衝突判定
	/// </summary>
	static bool IsCollisionPlaneToRay(const MyMath::Ray& ray, const MyMath::Plane& plane);

	/// <summary>
	/// 無限平面（Plane）と直線（Line）の衝突判定
	/// </summary>
	static bool IsCollisionPlaneToLine(const MyMath::Line& line, const MyMath::Plane& plane);

	// --- 三角形 ---
	/// <summary>
	/// 三角形（Triangle）と線分（Segment）の交差判定
	/// </summary>
	static bool IsCollisionTriangleToSegment(const MyMath::Triangle& triangle, const MyMath::Segment& segment);

	// --- AABB ---
	/// <summary>
	/// AABB（軸平行境界ボックス）と点（Vector3）の包含判定
	/// </summary>
	static bool IsCollisionAABBToPoint(const MyMath::AABB& aabb, const MyMath::Vector3& point);

	/// <summary>
	/// AABB（軸平行境界ボックス）同士の衝突判定
	/// </summary>
	static bool IsCollisionAABBToAABB(const MyMath::AABB& aabb1, const MyMath::AABB& aabb2);

	/// <summary>
	/// AABB（軸平行境界ボックス）と球（Sphere）の衝突判定
	/// </summary>
	static bool IsCollisionAABBToSphere(const MyMath::AABB& aabb, const MyMath::Sphere& sphere);

	/// <summary>
	/// AABB（軸平行境界ボックス）と線分（Segment）の衝突判定
	/// </summary>
	static bool IsCollisionAABBToSegment(const MyMath::AABB& aabb, const MyMath::Segment& segment);

	// --- OBB ---
	/// <summary>
	/// OBB（有向境界ボックス）同士の衝突判定（分離軸定理: SAT）
	/// </summary>
	static bool IsCollisionOBBToOBB(const MyMath::OBB& obb1, const MyMath::OBB& obb2);

	/// <summary>
	/// OBB（有向境界ボックス）と球（Sphere）の衝突判定
	/// </summary>
	static bool IsCollisionOBBToSphere(const MyMath::OBB& obb, const MyMath::Sphere& sphere);

	/// <summary>
	/// OBB（有向境界ボックス）と線分（Segment）の衝突判定
	/// </summary>
	static bool IsCollisionOBBToSegment(const MyMath::OBB& obb, const MyMath::Segment& segment);
};