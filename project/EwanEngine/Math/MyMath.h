#pragma once
#include <array>
#include <vector>

namespace MyMath {
	//=============================================================================
	// 行列とベクトル
	//=============================================================================


	struct Matrix3x3 {
		float m[3][3];
	};

	struct Matrix4x4 {
		float m[4][4];
	};

	typedef struct Vector2 {
		float x, y;
		Vector2& operator+=(const Vector2& obj) { x += obj.x; y += obj.y; return *this; }
		Vector2& operator-=(const Vector2& obj) { x -= obj.x; y -= obj.y; return *this; }
		Vector2& operator*=(float scalar) { x *= scalar; y *= scalar; return *this; }
		Vector2& operator/=(float scalar) { x /= scalar; y /= scalar; return *this; }
	} Vector2;

	typedef struct Vector3 {
		float x, y, z;
		Vector3& operator+=(const Vector3& obj) { x += obj.x; y += obj.y; z += obj.z; return *this; }
		Vector3& operator-=(const Vector3& obj) { x -= obj.x; y -= obj.y; z -= obj.z; return *this; }
		Vector3& operator*=(float scalar) { x *= scalar; y *= scalar; z *= scalar; return *this; }
		Vector3& operator/=(float scalar) { x /= scalar; y /= scalar; z /= scalar; return *this; }
	} Vector3;

	typedef struct Vector4 {
		float x, y, z, w;
		Vector4& operator+=(const Vector4& obj) { x += obj.x; y += obj.y; z += obj.z; w += obj.w; return *this; }
		Vector4& operator-=(const Vector4& obj) { x -= obj.x; y -= obj.y; z -= obj.z; w -= obj.w; return *this; }
		Vector4& operator*=(float scalar) { x *= scalar; y *= scalar; z *= scalar; w *= scalar; return *this; }
		Vector4& operator/=(float scalar) { x /= scalar; y /= scalar; z /= scalar; w /= scalar; return *this; }
	} Vector4;

	//=============================================================================
	// クォータニオン
	//=============================================================================


	typedef struct Quaternion {
		float x, y, z, w;
	} Quaternion;

	//=============================================================================
	// 図形
	//=============================================================================


	typedef struct Sphere {
		Vector3 center;
		float radius;
	} Sphere;

	typedef struct Line {
		Vector3 origin; // 始点
		Vector3 diff;   // 終点への差分ベクトル
	} Line;

	typedef struct Ray {
		Vector3 origin; // 始点
		Vector3 diff;   // 終点への差分ベクトル
	} Ray;

	typedef struct Segment {
		Vector3 origin; // 始点
		Vector3 diff;   // 終点への差分ベクトル
	} Segment;

	typedef struct Plane {
		Vector3 normal; // 法線
		float distance; // 距離
	} Plane;

	typedef struct Triangle {
		std::array<Vector3, 3> vertices; // 3つの頂点
	} Triangle;

	typedef struct AABB {
		Vector3 min;
		Vector3 max;
	} AABB;

	typedef struct Capsule {
		Segment segment;
		float radius;
	} Capsule;

	typedef struct OBB {
		Vector3 center;
		std::array<Vector3, 3> orientations; // 箱の向きの3本の軸（長さ1）
		Vector3 size;
	} OBB;

	//=============================================================================
	// トランスフォーム（拡縮・回転・移動）
	//=============================================================================


	struct EulerTransform {
		Vector3 scale;
		Vector3 rotate;
		Vector3 translate;
	};

	struct QuaternionTransform {
		Vector3 scale;
		Quaternion rotate;
		Vector3 translate;
	};

	//=============================================================================
	// 演算子と関数
	//=============================================================================


	// --- 演算子オーバーロード (Vector2) ---
	inline Vector2 operator*(const Vector2& v, float scalar) { return { v.x * scalar, v.y * scalar }; }
	inline Vector2 operator*(float scalar, const Vector2& v) { return { v.x * scalar, v.y * scalar }; }
	inline Vector2 operator+(const Vector2& v1, const Vector2& v2) { return { v1.x + v2.x, v1.y + v2.y }; }

	// --- 演算子オーバーロード (Vector3) ---
	inline Vector3 operator+(const Vector3& v1, const Vector3& v2) { return { v1.x + v2.x, v1.y + v2.y, v1.z + v2.z }; }
	inline Vector3 operator-(const Vector3& v1, const Vector3& v2) { return { v1.x - v2.x, v1.y - v2.y, v1.z - v2.z }; }
	inline Vector3 operator*(const Vector3& v, float scalar) { return { v.x * scalar, v.y * scalar, v.z * scalar }; }
	inline Vector3 operator*(float scalar, const Vector3& v) { return { v.x * scalar, v.y * scalar, v.z * scalar }; }
	inline Vector3 operator/(const Vector3& v, float scalar) { return { v.x / scalar, v.y / scalar, v.z / scalar }; }
	inline Vector3 operator-(const Vector3& v) { return { -v.x, -v.y, -v.z }; }
	inline Vector3 operator+(const Vector3& v) { return v; }
	inline Vector3 operator*(int scalar, const Vector3& v) { return { v.x * static_cast<float>(scalar), v.y * static_cast<float>(scalar), v.z * static_cast<float>(scalar) }; }
	inline Vector3 operator*(const Vector3& v, int scalar) { return { v.x * static_cast<float>(scalar), v.y * static_cast<float>(scalar), v.z * static_cast<float>(scalar) }; }

	// --- 行列の加法・減法・積関数 ---
	Matrix4x4 Add(const Matrix4x4& m1, const Matrix4x4& m2);
	Matrix4x4 Subtract(const Matrix4x4& m1, const Matrix4x4& m2);
	Matrix4x4 Multiply(const Matrix4x4& m1, const Matrix4x4& m2);

	// --- 演算子オーバーロード (Matrix4x4) ---
	inline Matrix4x4 operator+(const Matrix4x4& m1, const Matrix4x4& m2) { return Add(m1, m2); }
	inline Matrix4x4 operator-(const Matrix4x4& m1, const Matrix4x4& m2) { return Subtract(m1, m2); }
	inline Matrix4x4 operator*(const Matrix4x4& m1, const Matrix4x4& m2) { return Multiply(m1, m2); }

	// --- クォータニオン関数 ---
	Quaternion MakeIdentityQuaternion();
	Quaternion Conjugate(const Quaternion& q);
	float Norm(const Quaternion& q);
	Quaternion Normalize(const Quaternion& q);
	Quaternion Inverse(const Quaternion& q);
	Quaternion Multiply(const Quaternion& lhs, const Quaternion& rhs);
	inline Quaternion operator*(const Quaternion& q1, const Quaternion& q2) { return Multiply(q1, q2); }
	Quaternion MakeRotateAxisAngleQuaternion(const Vector3& axis, float angle);
	Vector3 RotateVector(const Vector3& vector, const Quaternion& rotation);
	Matrix4x4 MakeRotateMatrix(const Quaternion& q);
	Quaternion Slerp(const Quaternion& q1, const Quaternion& q2, float t);
	Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Quaternion& rotate, const Vector3& translate);

	/// <summary>
	/// オイラー角（ラジアン）→ クォータニオン。`MakeAffineMatrix(scale, Vector3 rotate, ...)` と同じ回り方
	/// （X → Y → Z の順に回す）になります。
	/// </summary>
	Quaternion MakeQuaternionFromEuler(const Vector3& radians);

	/// <summary>
	/// クォータニオン → オイラー角（ラジアン）。上の逆。Y が ±90度のとき（ジンバルロック）は Z を 0 にして X に寄せます
	/// </summary>
	Vector3 MakeEulerFromQuaternion(const Quaternion& q);

	// --- ベクトル・行列関数 ---
	Vector3 TransformVectorByMatrix(const Vector3& vector, const Matrix4x4& matrix);
	Matrix4x4 Inverse(const Matrix4x4& m);
	Matrix4x4 Transpose(const Matrix4x4& m);
	Matrix4x4 MakeIdentity4x4();
	Matrix4x4 MakeTranslateMatrix(const Vector3& translate);
	Matrix4x4 MakeScaleMatrix(const Vector3& scale);
	Matrix4x4 MakeRotateXMatrix(float radian);
	Matrix4x4 MakeRotateYMatrix(float radian);
	Matrix4x4 MakeRotateZMatrix(float radian);
	Matrix4x4 MakeRotateAxisMatrix(const Vector3& axis, float radian);
	Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Vector3& rotate, const Vector3& translate);
	Matrix4x4 MakePerspectiveFovMatrix(float fovY, float aspectRatio, float nearClip, float farClip);
	Matrix4x4 MakeOrthographicMatrix(float left, float top, float right, float bottom, float nearClip, float farClip);
	Matrix4x4 MakeViewportMatrix(float left, float top, float width, float height, float minDepth, float maxDepth);
	Matrix4x4 DirectionToDirection(const Vector3& from, const Vector3& to);
	Vector3 TransformNormal(const Vector3& v, const Matrix4x4& m);
	float Length(const Vector3& v);
	Vector3 Normalize(const Vector3& v);
	float Lerp(const float& a, const float& b, float t);
	Vector3 Lerp(const Vector3& a, const Vector3& b, float t);
	float LerpShortAngle(float a, float b, float t);

	// --- 距離・ベクトル演算 ---
	float Distance(const Vector2& v1, const Vector2& v2);
	float Distance(const Vector3& v1, const Vector3& v2);
	float Dot(const Vector3& v1, const Vector3& v2);
	Vector3 Cross(const Vector3& v1, const Vector3& v2);
	Vector3 Project(const Vector3& v1, const Vector3& v2); // 正射影ベクトル
	Vector3 Reflect(const Vector3& input, const Vector3& normal); // 反射ベクトル
	Vector3 ClosestPoint(const Vector3& point, const Segment& segment); // 最近接点
	Vector3 Perpendicular(const Vector3& vector); // 垂直ベクトル

	// --- 座標変換・スプライン ---
	Vector3 Project(const Vector3& vector, float viewportX, float viewportY, float viewportWidth, float viewportHeight, const Matrix4x4& viewMatrix, const Matrix4x4& projectionMatrix);
	Vector3 CatmullRomInterpolation(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3, float t);
	Vector3 CatmullRomPosition(const std::vector<Vector3>& points, float t);
}