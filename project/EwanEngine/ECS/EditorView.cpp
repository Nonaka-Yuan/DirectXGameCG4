#include "EditorView.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine::EditorView {

	namespace {
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>;

		Mode g_mode = Mode::Game;
		FreeCamera g_camera;
		Matrix4x4 g_view = MyMath::MakeIdentity4x4();
		Matrix4x4 g_projection = MyMath::MakeIdentity4x4();
		bool g_hasMatrices = false;

		Vector3 Row(const Matrix4x4& m, int row) { return { m.m[row][0], m.m[row][1], m.m[row][2] }; }
	}

	Mode GetMode() { return g_mode; }
	void SetMode(Mode mode) { g_mode = mode; }

	namespace { bool g_editorUsingKeys = false; }
	void SetEditorUsingKeys(bool using_) { g_editorUsingKeys = using_; }
	bool IsEditorUsingKeys() { return g_editorUsingKeys; }
	FreeCamera& GetCamera() { return g_camera; }

	Matrix4x4 CameraWorld() {
		// pitch（X）→ yaw（Y）の順に回す。エンジンの度のオイラー角と同じ X → Y → Z の決まり
		const MyMath::Quaternion rotation = MyMath::MakeQuaternionFromEuler({ g_camera.pitchDegrees * kDegToRad, g_camera.yawDegrees * kDegToRad, 0.0f });
		return MyMath::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, rotation, g_camera.position);
	}

	Matrix4x4 CameraView() { return MyMath::Inverse(CameraWorld()); }
	Vector3 CameraForward() { return MyMath::Normalize(Row(CameraWorld(), 2)); }
	Vector3 CameraRight() { return MyMath::Normalize(Row(CameraWorld(), 0)); }
	Vector3 CameraUp() { return MyMath::Normalize(Row(CameraWorld(), 1)); }

	void CopyFromWorld(const Matrix4x4& world, float fovDegrees) {
		g_camera.position = Row(world, 3);
		const Vector3 forward = MyMath::Normalize(Row(world, 2));
		// 前の向きから yaw と pitch を戻す（+Z が yaw 0、下を向くと pitch が正）
		g_camera.yawDegrees = std::atan2(forward.x, forward.z) * kRadToDeg;
		g_camera.pitchDegrees = std::asin((std::clamp)(-forward.y, -1.0f, 1.0f)) * kRadToDeg;
		g_camera.fovDegrees = fovDegrees;
		g_camera.initialized = true;
	}

	void SetLastMatrices(const Matrix4x4& view, const Matrix4x4& projection) {
		g_view = view;
		g_projection = projection;
		g_hasMatrices = true;
	}
	const Matrix4x4& GetLastView() { return g_view; }
	const Matrix4x4& GetLastProjection() { return g_projection; }
	bool HasLastMatrices() { return g_hasMatrices; }

	bool ScreenRay(float u, float v, Vector3& origin, Vector3& direction) {
		if (!g_hasMatrices) { return false; }
		// 画面の点 → 正規化された座標（x は右へ +1、y は上へ +1）。近い面（z=0）と遠い面（z=1）の2点を、ビュー×射影の逆で戻す
		const float x = u * 2.0f - 1.0f;
		const float y = 1.0f - v * 2.0f;
		const Matrix4x4 inverse = MyMath::Inverse(MyMath::Multiply(g_view, g_projection));
		const Vector3 nearPoint = MyMath::TransformVectorByMatrix({ x, y, 0.0f }, inverse);
		const Vector3 farPoint = MyMath::TransformVectorByMatrix({ x, y, 1.0f }, inverse);
		origin = nearPoint;
		direction = MyMath::Normalize(farPoint - nearPoint);
		return true;
	}
}
