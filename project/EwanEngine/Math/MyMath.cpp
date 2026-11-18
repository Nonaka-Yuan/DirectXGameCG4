#include "MyMath.h"

#include <cmath>
#include <cassert>
#include <numbers>
#include <algorithm>

namespace MyMath {

	//=============================================================================
	// クォータニオン
	//=============================================================================


	// ===== 回転なし =====
	Quaternion MakeIdentityQuaternion() {
		return { 0.0f, 0.0f, 0.0f, 1.0f };
	}

	// ===== 共役（虚部の符号を反転） =====
	Quaternion Conjugate(const Quaternion& q) {
		return { -q.x, -q.y, -q.z, q.w };
	}

	// ===== 長さ =====
	float Norm(const Quaternion& q) {
		return std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	}

	// ===== 長さ1にする =====
	Quaternion Normalize(const Quaternion& q) {
		float norm = Norm(q);
		if (norm != 0.0f) {
			return { q.x / norm, q.y / norm, q.z / norm, q.w / norm };
		}
		return q;
	}

	// ===== 逆（共役 ÷ 長さの2乗） =====
	Quaternion Inverse(const Quaternion& q) {
		float normSquared = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
		if (normSquared != 0.0f) {
			Quaternion conj = Conjugate(q);
			return { conj.x / normSquared, conj.y / normSquared, conj.z / normSquared, conj.w / normSquared };
		}
		return q;
	}

	// ===== 積（回転を重ねる） =====
	Quaternion Multiply(const Quaternion& lhs, const Quaternion& rhs) {
		Quaternion result;
		result.x = lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y;
		result.y = lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x;
		result.z = lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w;
		result.w = lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z;
		return result;
	}

	// ===== 軸と角度から作る =====
	Quaternion MakeRotateAxisAngleQuaternion(const Vector3& axis, float angle) {
		Vector3 n = Normalize(axis);
		float halfAngle = angle / 2.0f;
		float sinHalf = std::sin(halfAngle);
		float cosHalf = std::cos(halfAngle);
		return { n.x * sinHalf, n.y * sinHalf, n.z * sinHalf, cosHalf };
	}

	// ===== ベクトルを回す =====
	Vector3 RotateVector(const Vector3& vector, const Quaternion& rotation) {
		// ベクトルを虚部に入れたクォータニオン v を q * v * q^-1 で挟むと、回したベクトルになる（単位クォータニオンなので逆 = 共役）
		Quaternion vq = { vector.x, vector.y, vector.z, 0.0f };
		Quaternion conj = Conjugate(rotation);
		Quaternion result = rotation * vq * conj;
		return { result.x, result.y, result.z };
	}

	// ===== 回転行列にする =====
	Matrix4x4 MakeRotateMatrix(const Quaternion& q) {
		Matrix4x4 result = MakeIdentity4x4();
		float xx = q.x * q.x; float yy = q.y * q.y; float zz = q.z * q.z;
		float xy = q.x * q.y; float xz = q.x * q.z; float yz = q.y * q.z;
		float wx = q.w * q.x; float wy = q.w * q.y; float wz = q.w * q.z;

		result.m[0][0] = 1.0f - 2.0f * (yy + zz);
		result.m[0][1] = 2.0f * (xy + wz);
		result.m[0][2] = 2.0f * (xz - wy);

		result.m[1][0] = 2.0f * (xy - wz);
		result.m[1][1] = 1.0f - 2.0f * (xx + zz);
		result.m[1][2] = 2.0f * (yz + wx);

		result.m[2][0] = 2.0f * (xz + wy);
		result.m[2][1] = 2.0f * (yz - wx);
		result.m[2][2] = 1.0f - 2.0f * (xx + yy);
		return result;
	}

	// ===== オイラー角から作る =====
	Quaternion MakeQuaternionFromEuler(const Vector3& radians) {
		// 行ベクトルの流儀では M(qb * qa) = M(qa) * M(qb)。Rx * Ry * Rz と同じにするには qz * qy * qx
		const Quaternion qx = MakeRotateAxisAngleQuaternion({ 1.0f, 0.0f, 0.0f }, radians.x);
		const Quaternion qy = MakeRotateAxisAngleQuaternion({ 0.0f, 1.0f, 0.0f }, radians.y);
		const Quaternion qz = MakeRotateAxisAngleQuaternion({ 0.0f, 0.0f, 1.0f }, radians.z);
		return Normalize(Multiply(qz, Multiply(qy, qx)));
	}

	// ===== オイラー角にする =====
	Vector3 MakeEulerFromQuaternion(const Quaternion& q) {
		// Rx * Ry * Rz を展開すると m02 = -sin(y), m12 = sin(x)cos(y), m22 = cos(x)cos(y), m01 = cos(y)sin(z), m00 = cos(y)cos(z)
		const Matrix4x4 m = MakeRotateMatrix(Normalize(q));
		const float sy = std::clamp(-m.m[0][2], -1.0f, 1.0f);
		const float y = std::asin(sy);
		if (std::abs(sy) < 0.9999f) {
			return { std::atan2(m.m[1][2], m.m[2][2]), y, std::atan2(m.m[0][1], m.m[0][0]) };
		}
		// ジンバルロック（Y が ±90度）。Z を 0 とすると m10 = sin(x)sin(y), m11 = cos(x)
		return { std::atan2(m.m[1][0] * sy, m.m[1][1]), y, 0.0f };
	}

	// ===== 球面線形補間 =====
	Quaternion Slerp(const Quaternion& q0, const Quaternion& q1, float t) {
		// q と -q は同じ回転。内積が負なら片方を裏返し、短い方の弧で回す
		float dot = q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w;
		Quaternion q0_copy = q0;

		if (dot < 0.0f) {
			q0_copy = { -q0.x, -q0.y, -q0.z, -q0.w };
			dot = -dot;
		}
		if (dot >= 1.0f) return q0_copy;

		float theta = std::acos(dot);
		float sinTheta = std::sin(theta);
		float scale0, scale1;

		if (sinTheta < 0.0001f) {
			// ほとんど同じ向き。sin で割ると誤差が大きいので線形補間にする
			scale0 = 1.0f - t;
			scale1 = t;
		} else {
			scale0 = std::sin((1.0f - t) * theta) / sinTheta;
			scale1 = std::sin(t * theta) / sinTheta;
		}

		Quaternion result;
		result.x = scale0 * q0_copy.x + scale1 * q1.x;
		result.y = scale0 * q0_copy.y + scale1 * q1.y;
		result.z = scale0 * q0_copy.z + scale1 * q1.z;
		result.w = scale0 * q0_copy.w + scale1 * q1.w;
		return result;
	}

	// ===== 拡縮・回転（クォータニオン）・移動の行列 =====
	Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Quaternion& rotate, const Vector3& translate) {
		Matrix4x4 matScale = MakeScaleMatrix(scale);
		Matrix4x4 matRotate = MakeRotateMatrix(rotate);
		Matrix4x4 matTranslate = MakeTranslateMatrix(translate);
		return matScale * matRotate * matTranslate;
	}

	//=============================================================================
	// 行列
	//=============================================================================


	// ===== 点を行列で変換する（w で割る） =====
	Vector3 TransformVectorByMatrix(const Vector3& vector, const Matrix4x4& matrix) {
		Vector3 result;
		result.x = vector.x * matrix.m[0][0] + vector.y * matrix.m[1][0] + vector.z * matrix.m[2][0] + 1.0f * matrix.m[3][0];
		result.y = vector.x * matrix.m[0][1] + vector.y * matrix.m[1][1] + vector.z * matrix.m[2][1] + 1.0f * matrix.m[3][1];
		result.z = vector.x * matrix.m[0][2] + vector.y * matrix.m[1][2] + vector.z * matrix.m[2][2] + 1.0f * matrix.m[3][2];
		float w = vector.x * matrix.m[0][3] + vector.y * matrix.m[1][3] + vector.z * matrix.m[2][3] + 1.0f * matrix.m[3][3];
		assert(w != 0.0f);
		result.x /= w; result.y /= w; result.z /= w;
		return result;
	}

	// ===== 和 =====
	Matrix4x4 Add(const Matrix4x4& m1, const Matrix4x4& m2) {
		Matrix4x4 result;
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) result.m[i][j] = m1.m[i][j] + m2.m[i][j];
		}
		return result;
	}

	// ===== 差 =====
	Matrix4x4 Subtract(const Matrix4x4& m1, const Matrix4x4& m2) {
		Matrix4x4 result;
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) result.m[i][j] = m1.m[i][j] - m2.m[i][j];
		}
		return result;
	}

	// ===== 積 =====
	Matrix4x4 Multiply(const Matrix4x4& m1, const Matrix4x4& m2) {
		Matrix4x4 result;
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) {
				result.m[i][j] = 0;
				for (int k = 0; k < 4; k++) result.m[i][j] += m1.m[i][k] * m2.m[k][j];
			}
		}
		return result;
	}

	// ===== 逆行列 =====
	Matrix4x4 Inverse(const Matrix4x4& m) {
		float det;
		Matrix4x4 result;

		// 上2行・下2行から取った 2x2 の小行列式（b00〜b11）を組み合わせて、行列式と余因子を求める（ラプラス展開を手で展開した形）

		float b00 = m.m[0][0] * m.m[1][1] - m.m[0][1] * m.m[1][0];
		float b01 = m.m[0][0] * m.m[1][2] - m.m[0][2] * m.m[1][0];
		float b02 = m.m[0][0] * m.m[1][3] - m.m[0][3] * m.m[1][0];
		float b03 = m.m[0][1] * m.m[1][2] - m.m[0][2] * m.m[1][1];
		float b04 = m.m[0][1] * m.m[1][3] - m.m[0][3] * m.m[1][1];
		float b05 = m.m[0][2] * m.m[1][3] - m.m[0][3] * m.m[1][2];

		float b06 = m.m[2][0] * m.m[3][1] - m.m[2][1] * m.m[3][0];
		float b07 = m.m[2][0] * m.m[3][2] - m.m[2][2] * m.m[3][0];
		float b08 = m.m[2][0] * m.m[3][3] - m.m[2][3] * m.m[3][0];
		float b09 = m.m[2][1] * m.m[3][2] - m.m[2][2] * m.m[3][1];
		float b10 = m.m[2][1] * m.m[3][3] - m.m[2][3] * m.m[3][1];
		float b11 = m.m[2][2] * m.m[3][3] - m.m[2][3] * m.m[3][2];

		det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;

		if (det == 0.0f) return MakeIdentity4x4();
		float invDet = 1.0f / det;

		result.m[0][0] = (m.m[1][1] * b11 - m.m[1][2] * b10 + m.m[1][3] * b09) * invDet;
		result.m[0][1] = (-m.m[0][1] * b11 + m.m[0][2] * b10 - m.m[0][3] * b09) * invDet;
		result.m[0][2] = (m.m[3][1] * b05 - m.m[3][2] * b04 + m.m[3][3] * b03) * invDet;
		result.m[0][3] = (-m.m[2][1] * b05 + m.m[2][2] * b04 - m.m[2][3] * b03) * invDet;
		result.m[1][0] = (-m.m[1][0] * b11 + m.m[1][2] * b08 - m.m[1][3] * b07) * invDet;
		result.m[1][1] = (m.m[0][0] * b11 - m.m[0][2] * b08 + m.m[0][3] * b07) * invDet;
		result.m[1][2] = (-m.m[3][0] * b05 + m.m[3][2] * b02 - m.m[3][3] * b01) * invDet;
		result.m[1][3] = (m.m[2][0] * b05 - m.m[2][2] * b02 + m.m[2][3] * b01) * invDet;
		result.m[2][0] = (m.m[1][0] * b10 - m.m[1][1] * b08 + m.m[1][3] * b06) * invDet;
		result.m[2][1] = (-m.m[0][0] * b10 + m.m[0][1] * b08 - m.m[0][3] * b06) * invDet;
		result.m[2][2] = (m.m[3][0] * b04 - m.m[3][1] * b02 + m.m[3][3] * b00) * invDet;
		result.m[2][3] = (-m.m[2][0] * b04 + m.m[2][1] * b02 - m.m[2][3] * b00) * invDet;
		result.m[3][0] = (-m.m[1][0] * b09 + m.m[1][1] * b07 - m.m[1][2] * b06) * invDet;
		result.m[3][1] = (m.m[0][0] * b09 - m.m[0][1] * b07 + m.m[0][2] * b06) * invDet;
		result.m[3][2] = (-m.m[3][0] * b03 + m.m[3][1] * b01 - m.m[3][2] * b00) * invDet;
		result.m[3][3] = (m.m[2][0] * b03 - m.m[2][1] * b01 + m.m[2][2] * b00) * invDet;

		return result;
	}

	// ===== 転置 =====
	Matrix4x4 Transpose(const Matrix4x4& m) {
		Matrix4x4 result;
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) {
				result.m[i][j] = m.m[j][i];
			}
		}
		return result;
	}

	// ===== 単位行列 =====
	Matrix4x4 MakeIdentity4x4() {
		Matrix4x4 result;
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) {
				result.m[i][j] = (i == j) ? 1.0f : 0.0f;
			}
		}
		return result;
	}

	// ===== 移動の行列 =====
	Matrix4x4 MakeTranslateMatrix(const Vector3& translate) {
		Matrix4x4 result = MakeIdentity4x4();
		result.m[3][0] = translate.x;
		result.m[3][1] = translate.y;
		result.m[3][2] = translate.z;
		return result;
	}

	// ===== 拡縮の行列 =====
	Matrix4x4 MakeScaleMatrix(const Vector3& scale) {
		Matrix4x4 result = MakeIdentity4x4();
		result.m[0][0] = scale.x;
		result.m[1][1] = scale.y;
		result.m[2][2] = scale.z;
		return result;
	}

	// ===== X 軸まわりの回転行列 =====
	Matrix4x4 MakeRotateXMatrix(float radian) {
		float s = std::sin(radian);
		float c = std::cos(radian);
		return { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, s, 0.0f, 0.0f, -s, c, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
	}

	// ===== Y 軸まわりの回転行列 =====
	Matrix4x4 MakeRotateYMatrix(float radian) {
		float s = std::sin(radian);
		float c = std::cos(radian);
		return { c, 0.0f, -s, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, s, 0.0f, c, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
	}

	// ===== Z 軸まわりの回転行列 =====
	Matrix4x4 MakeRotateZMatrix(float radian) {
		float s = std::sin(radian);
		float c = std::cos(radian);
		return { c, s, 0.0f, 0.0f, -s, c, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
	}

	// ===== 任意の軸まわりの回転行列 =====
	// ロドリゲスの回転公式を行列にした形（axis は長さ1の前提）
	Matrix4x4 MakeRotateAxisMatrix(const Vector3& axis, float radian) {
		float x = axis.x, y = axis.y, z = axis.z;
		float c = std::cos(radian), s = std::sin(radian);
		float t = 1.0f - c;

		Matrix4x4 result;
		result.m[0][0] = x * x * t + c;
		result.m[0][1] = x * y * t + z * s;
		result.m[0][2] = x * z * t - y * s;
		result.m[0][3] = 0.0f;

		result.m[1][0] = x * y * t - z * s;
		result.m[1][1] = y * y * t + c;
		result.m[1][2] = y * z * t + x * s;
		result.m[1][3] = 0.0f;

		result.m[2][0] = x * z * t + y * s;
		result.m[2][1] = y * z * t - x * s;
		result.m[2][2] = z * z * t + c;
		result.m[2][3] = 0.0f;

		result.m[3][0] = 0.0f; result.m[3][1] = 0.0f; result.m[3][2] = 0.0f; result.m[3][3] = 1.0f;
		return result;
	}

	// ===== 拡縮・回転（オイラー角）・移動の行列 =====
	Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Vector3& rotate, const Vector3& translate) {
		Matrix4x4 scaleMatrix = MakeScaleMatrix(scale);
		Matrix4x4 rotateXMatrix = MakeRotateXMatrix(rotate.x);
		Matrix4x4 rotateYMatrix = MakeRotateYMatrix(rotate.y);
		Matrix4x4 rotateZMatrix = MakeRotateZMatrix(rotate.z);
		Matrix4x4 rotateMatrix = Multiply(rotateXMatrix, Multiply(rotateYMatrix, rotateZMatrix));
		Matrix4x4 translateMatrix = MakeTranslateMatrix(translate);
		return Multiply(scaleMatrix, Multiply(rotateMatrix, translateMatrix));
	}

	// ===== 透視投影の行列 =====
	Matrix4x4 MakePerspectiveFovMatrix(float fovY, float aspectRatio, float nearClip, float farClip) {
		Matrix4x4 result = { 0 };
		float cot = 1.0f / std::tan(fovY / 2.0f);
		result.m[0][0] = (1.0f / aspectRatio) * cot;
		result.m[1][1] = cot;
		result.m[2][2] = farClip / (farClip - nearClip);
		result.m[2][3] = 1.0f;
		result.m[3][2] = (-nearClip * farClip) / (farClip - nearClip);
		return result;
	}

	// ===== 平行投影の行列 =====
	Matrix4x4 MakeOrthographicMatrix(float left, float top, float right, float bottom, float nearClip, float farClip) {
		Matrix4x4 result = { 0 };
		result.m[0][0] = 2.0f / (right - left);
		result.m[1][1] = 2.0f / (top - bottom);
		result.m[2][2] = 1.0f / (farClip - nearClip);
		result.m[3][0] = (left + right) / (left - right);
		result.m[3][1] = (top + bottom) / (bottom - top);
		result.m[3][2] = nearClip / (nearClip - farClip);
		result.m[3][3] = 1.0f;
		return result;
	}

	// ===== ビューポート変換の行列 =====
	Matrix4x4 MakeViewportMatrix(float left, float top, float width, float height, float minDepth, float maxDepth) {
		Matrix4x4 result = { 0 };
		result.m[0][0] = width / 2.0f;
		result.m[1][1] = -height / 2.0f;
		result.m[2][2] = maxDepth - minDepth;
		result.m[3][0] = left + (width / 2.0f);
		result.m[3][1] = top + (height / 2.0f);
		result.m[3][2] = minDepth;
		result.m[3][3] = 1.0f;
		return result;
	}

	// ===== ある向きを別の向きへ回す行列 =====
	Matrix4x4 DirectionToDirection(const Vector3& from, const Vector3& to) {
		Vector3 u = Normalize(from);
		Vector3 v = Normalize(to);
		float dot = Dot(u, v);

		if (dot > 1.0f) dot = 1.0f;
		if (dot < -1.0f) dot = -1.0f;
		if (dot >= 0.99999f) return MakeIdentity4x4();

		if (dot <= -0.99999f) {
			// 真逆の向き。外積が 0 になって軸が決まらないので、u と直交する軸（u の一番小さい成分の軸との外積）で 180 度回す
			Vector3 crossAxis;
			if (std::abs(u.x) < std::abs(u.y) && std::abs(u.x) < std::abs(u.z)) {
				crossAxis = { 1.0f, 0.0f, 0.0f };
			} else if (std::abs(u.y) < std::abs(u.z)) {
				crossAxis = { 0.0f, 1.0f, 0.0f };
			} else {
				crossAxis = { 0.0f, 0.0f, 1.0f };
			}
			Vector3 axis = Normalize(Cross(u, crossAxis));
			return MakeRotateAxisMatrix(axis, std::numbers::pi_v<float>);
		}

		Vector3 axis = Normalize(Cross(u, v));
		float angle = std::acos(dot);
		return MakeRotateAxisMatrix(axis, angle);
	}

	// ===== 向きを行列で変換する（移動を入れない） =====
	Vector3 TransformNormal(const Vector3& v, const Matrix4x4& m) {
		return {
			v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
			v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
			v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2]
		};
	}

	//=============================================================================
	// ベクトル
	//=============================================================================


	// ===== 長さ =====
	float Length(const Vector3& v) {
		return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
	}

	// ===== 長さ1にする（長さ0なら0） =====
	Vector3 Normalize(const Vector3& v) {
		float len = Length(v);
		if (len != 0.0f) {
			return { v.x / len, v.y / len, v.z / len };
		}
		return { 0.0f, 0.0f, 0.0f };
	}

	// ===== 数の線形補間 =====
	float Lerp(const float& a, const float& b, float t) {
		return a + (b - a) * t;
	}

	// ===== ベクトルの線形補間 =====
	Vector3 Lerp(const Vector3& a, const Vector3& b, float t) {
		return a + (b - a) * t;
	}

	// ===== 角度の補間（近い方へ回る） =====
	float LerpShortAngle(float a, float b, float t) {
		// 差を -π〜π に折りたたんでから補間する（350度 → 10度 を、逆回りの 340度ではなく 20度で回る）
		float diff = b - a;
		diff = std::fmod(diff + std::numbers::pi_v<float>, 2.0f * std::numbers::pi_v<float>);
		if (diff < 0) diff += 2.0f * std::numbers::pi_v<float>;
		diff -= std::numbers::pi_v<float>;
		return a + diff * t;
	}

	// ===== 2D の距離 =====
	float Distance(const Vector2& v1, const Vector2& v2) {
		float dx = v2.x - v1.x;
		float dy = v2.y - v1.y;
		return std::sqrt(dx * dx + dy * dy);
	}

	// ===== 3D の距離 =====
	float Distance(const Vector3& v1, const Vector3& v2) {
		float dx = v2.x - v1.x;
		float dy = v2.y - v1.y;
		float dz = v2.z - v1.z;
		return std::sqrt(dx * dx + dy * dy + dz * dz);
	}

	// ===== 内積 =====
	float Dot(const Vector3& v1, const Vector3& v2) {
		return v1.x * v2.x + v1.y * v2.y + v1.z * v2.z;
	}

	// ===== 外積 =====
	Vector3 Cross(const Vector3& v1, const Vector3& v2) {
		return {
			v1.y * v2.z - v1.z * v2.y,
			v1.z * v2.x - v1.x * v2.z,
			v1.x * v2.y - v1.y * v2.x
		};
	}

	// ===== 正射影（v1 を v2 の向きへ落とす） =====
	Vector3 Project(const Vector3& v1, const Vector3& v2) {
		float lengthSq = Dot(v2, v2);
		if (lengthSq == 0.0f) {
			return { 0.0f, 0.0f, 0.0f };
		}
		float t = Dot(v1, v2) / lengthSq;
		return t * v2;
	}

	// ===== 反射 =====
	Vector3 Reflect(const Vector3& input, const Vector3& normal) {
		float dot = Dot(input, normal);
		return input - 2.0f * dot * normal;
	}

	// ===== 線分の上で一番近い点 =====
	Vector3 ClosestPoint(const Vector3& point, const Segment& segment) {
		Vector3 originToPoint = point - segment.origin;
		float lengthSq = Dot(segment.diff, segment.diff);
		if (lengthSq == 0.0f) return segment.origin;

		float t = Dot(originToPoint, segment.diff) / lengthSq;
		t = std::fmax(0.0f, std::fmin(t, 1.0f));
		return segment.origin + (t * segment.diff);
	}

	// ===== 直交するベクトルを1つ =====
	Vector3 Perpendicular(const Vector3& vector) {
		if (vector.x != 0.0f || vector.y != 0.0f) {
			return { -vector.y, vector.x, 0.0f };
		}
		return { 0.0f, -vector.z, vector.y };
	}

	//=============================================================================
	// 座標変換・スプライン
	//=============================================================================


	// ===== ワールドの点を画面の点へ =====
	Vector3 Project(const Vector3& vector, float viewportX, float viewportY, float viewportWidth, float viewportHeight, const Matrix4x4& viewMatrix, const Matrix4x4& projectionMatrix) {
		Matrix4x4 matViewProj = Multiply(viewMatrix, projectionMatrix);
		Matrix4x4 matViewport = MakeViewportMatrix(viewportX, viewportY, viewportWidth, viewportHeight, 0.0f, 1.0f);
		Matrix4x4 matTransform = Multiply(matViewProj, matViewport);
		return TransformVectorByMatrix(vector, matTransform);
	}

	// ===== Catmull-Rom の1区間（p1 → p2） =====
	Vector3 CatmullRomInterpolation(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3, float t) {
		// 3次式 s * (e3 t^3 + e2 t^2 + e1 t + e0) の係数。s = 0.5 が標準の Catmull-Rom
		const float s = 0.5f;
		float t2 = t * t;
		float t3 = t2 * t;

		Vector3 e3 = -p0 + 3 * p1 - 3 * p2 + p3;
		Vector3 e2 = 2 * p0 - 5 * p1 + 4 * p2 - p3;
		Vector3 e1 = -p0 + p2;
		Vector3 e0 = 2 * p1;

		return s * (e3 * t3 + e2 * t2 + e1 * t + e0);
	}

	// ===== 制御点の並び全体での位置（t は 0〜1） =====
	Vector3 CatmullRomPosition(const std::vector<Vector3>& points, float t) {
		assert(points.size() >= 4 && "制御点は4点以上必要です");

		// --- t がどの区間か、区間の中のどこか ---
		size_t division = points.size() - 1;
		float areaWidth = 1.0f / division;

		float t_2 = std::fmod(t, areaWidth) * division;
		t_2 = std::clamp(t_2, 0.0f, 1.0f);

		size_t index = static_cast<size_t>(t / areaWidth);
		index = std::clamp(index, size_t(0), division - 1);

		// --- 区間の前後の4点（端では端の点を繰り返す） ---
		size_t index0 = (index == 0) ? index : index - 1;
		size_t index1 = index;
		size_t index2 = index + 1;
		size_t index3 = index + 2;

		if (index == 0) index0 = index1;
		if (index3 >= points.size()) index3 = index2;

		const Vector3& p0 = points[index0];
		const Vector3& p1 = points[index1];
		const Vector3& p2 = points[index2];
		const Vector3& p3 = points[index3];

		return CatmullRomInterpolation(p0, p1, p2, p3, t_2);
	}
}