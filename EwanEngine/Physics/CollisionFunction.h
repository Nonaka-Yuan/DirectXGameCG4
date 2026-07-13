#pragma once
#include "Math/MyMath.h"

class CollisionFunction {
public:
	// 球と球
	static bool IsCollisionSphereToSphere(const MyMath::Sphere& s1, const MyMath::Sphere& s2);

	// 平面と球
	static bool IsCollisionPlaneToSphere(const MyMath::Sphere& sphere, const MyMath::Plane& plane);

	// 平面と線分
	static bool IsCollisionPlaneToSegment(const MyMath::Segment& segment, const MyMath::Plane& plane);

	// 平面と半直線(Ray)
	static bool IsCollisionPlaneToRay(const MyMath::Ray& ray, const MyMath::Plane& plane);

	// 平面と直線(Line)
	static bool IsCollisionPlaneToLine(const MyMath::Line& line, const MyMath::Plane& plane);

	// 三角形と線分
	static bool IsCollisionTriangleToSegment(const MyMath::Triangle& triangle, const MyMath::Segment& segment);

	// AABBと点(Vector3)
	static bool IsCollisionAABBToPoint(const MyMath::AABB& aabb, const MyMath::Vector3& point);

	// AABBとAABB
	static bool IsCollisionAABBToAABB(const MyMath::AABB& aabb1, const MyMath::AABB& aabb2);

	// AABBと球
	static bool IsCollisionAABBToSphere(const MyMath::AABB& aabb, const MyMath::Sphere& sphere);

	// AABBと線分
	static bool IsCollisionAABBToSegment(const MyMath::AABB& aabb, const MyMath::Segment& segment);

	// OBBとOBB
	static bool IsCollisionOBBToOBB(const MyMath::OBB& obb1, const MyMath::OBB& obb2);

	// OBBと球
	static bool IsCollisionOBBToSphere(const MyMath::OBB& obb, const MyMath::Sphere& sphere);

	// OBBと線分
	static bool IsCollisionOBBToSegment(const MyMath::OBB& obb, const MyMath::Segment& segment);
};