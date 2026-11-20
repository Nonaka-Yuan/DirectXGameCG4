#include "EditorView.h"

#include <algorithm>
#include <cmath>
#include <numbers>

using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine::EditorView {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>;

		Mode g_mode = Mode::Game;
		FreeCamera g_camera;
		Matrix4x4 g_view = MyMath::MakeIdentity4x4();
		Matrix4x4 g_projection = MyMath::MakeIdentity4x4();
		bool g_hasMatrices = false;

		// ===== 行列の1行を Vector3 で取る =====
		Vector3 Row(const Matrix4x4& m, int row) { return { m.m[row][0], m.m[row][1], m.m[row][2] }; }
	}

	//=============================================================================
	// 見え方とキー
	//=============================================================================


	// ===== 今の見え方 =====
	Mode GetMode() { return g_mode; }

	// ===== 見え方を切り替える =====
	void SetMode(Mode mode) { g_mode = mode; }

	namespace { bool g_editorUsingKeys = false; }

	// ===== エディタがキーを使っているかを入れる =====
	void SetEditorUsingKeys(bool using_) { g_editorUsingKeys = using_; }

	// ===== エディタがキーを使っているか =====
	bool IsEditorUsingKeys() { return g_editorUsingKeys; }

	namespace { bool g_capturingInput = false; }

	// ===== エディタが押して決めるのを待っているかを入れる =====
	void SetCapturingInput(bool capturing) { g_capturingInput = capturing; }

	// ===== エディタが押して決めるのを待っているか =====
	bool IsCapturingInput() { return g_capturingInput; }

	//=============================================================================
	// 自由なカメラ
	//=============================================================================


	// ===== 自由なカメラ =====
	FreeCamera& GetCamera() { return g_camera; }

	// ===== ワールド行列 =====
	Matrix4x4 CameraWorld() {
		// pitch（X）→ yaw（Y）の順に回す。エンジンの度のオイラー角と同じ X → Y → Z の決まり
		const MyMath::Quaternion rotation = MyMath::MakeQuaternionFromEuler({ g_camera.pitchDegrees * kDegToRad, g_camera.yawDegrees * kDegToRad, 0.0f });
		return MyMath::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, rotation, g_camera.position);
	}

	// ===== ビュー行列 =====
	Matrix4x4 CameraView() { return MyMath::Inverse(CameraWorld()); }

	// ===== 前の向き（ワールド行列の 3 行目） =====
	Vector3 CameraForward() { return MyMath::Normalize(Row(CameraWorld(), 2)); }

	// ===== 右の向き（ワールド行列の 1 行目） =====
	Vector3 CameraRight() { return MyMath::Normalize(Row(CameraWorld(), 0)); }

	// ===== 上の向き（ワールド行列の 2 行目） =====
	Vector3 CameraUp() { return MyMath::Normalize(Row(CameraWorld(), 1)); }

	// ===== ゲームのカメラから位置と向きを写す =====
	void CopyFromWorld(const Matrix4x4& world, float fovDegrees) {
		g_camera.position = Row(world, 3);
		const Vector3 forward = MyMath::Normalize(Row(world, 2));
		// 前の向きから yaw と pitch を戻す（+Z が yaw 0、下を向くと pitch が正）
		g_camera.yawDegrees = std::atan2(forward.x, forward.z) * kRadToDeg;
		g_camera.pitchDegrees = std::asin((std::clamp)(-forward.y, -1.0f, 1.0f)) * kRadToDeg;
		g_camera.fovDegrees = fovDegrees;
		g_camera.initialized = true;
	}

	//=============================================================================
	// 最後に描いた行列とクリックの光線
	//=============================================================================


	// ===== 描画に使った行列を覚える =====
	void SetLastMatrices(const Matrix4x4& view, const Matrix4x4& projection) {
		g_view = view;
		g_projection = projection;
		g_hasMatrices = true;
	}

	// ===== 最後のビュー行列 =====
	const Matrix4x4& GetLastView() { return g_view; }

	// ===== 最後の射影行列 =====
	const Matrix4x4& GetLastProjection() { return g_projection; }

	// ===== 行列を覚えているか =====
	bool HasLastMatrices() { return g_hasMatrices; }

	// ===== 画面の点からワールドへの光線 =====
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
