#include "DebugCamera.h"
#include "EwanEngine\Input\Input.h"

using namespace MyMath;

namespace EwanEngine {
	void DebugCamera::Initialize() {
		pitch_ = 0.0f;
		yaw_ = 0.0f;
		roll_ = 0.0f;
		matRot_ = MakeIdentity4x4();
		translation_ = { 0.0f, 0.0f, -50.0f };

		Update();

		projectionMatrix_ = MakePerspectiveFovMatrix(0.45f, 1280.0f / 720.0f, 0.1f, 1000.0f);
	}

	void DebugCamera::Update() {
		Input* input = Input::GetInstance();
		DIMOUSESTATE mouseMove = input->GetMouseMove();

		const float rotateSpeed = 0.005f;
		const float panSpeed = 0.1f;
		const float zoomSpeed = 0.3f;
		const float moveSpeed = 0.3f;

		const float keyRotateSpeed = 0.02f;

		// RMB: rotate(ピッチ・ヨーのみを加算。Z軸成分は持たせない)
		if (input->PushMouseButton(1)) {
			pitch_ += mouseMove.lY * rotateSpeed;
			yaw_ += mouseMove.lX * rotateSpeed;
		}

		// 1. 上下矢印キーで「X軸回転（ピッチ / 上下を見上げる・見下ろす）」
		if (input->PushKey(DIK_UP))   pitch_ -= keyRotateSpeed;
		if (input->PushKey(DIK_DOWN)) pitch_ += keyRotateSpeed;

		// 2. Shiftキーの有無で左右矢印キーの役割を切り替える
		if (input->PushKey(DIK_LSHIFT) || input->PushKey(DIK_RSHIFT)) {
			// Shift + 左右矢印キーで「Z軸回転（ロール / 画面の傾き）」
			if (input->PushKey(DIK_LEFT))  roll_ -= keyRotateSpeed;
			if (input->PushKey(DIK_RIGHT)) roll_ += keyRotateSpeed;
		} else {
			// 通常の左右矢印キーで「Y軸回転（ヨー / 左右を振り向く）」
			if (input->PushKey(DIK_LEFT))  yaw_ -= keyRotateSpeed;
			if (input->PushKey(DIK_RIGHT)) yaw_ += keyRotateSpeed;
		}

		// 角度から回転行列を毎フレーム再構築する
		matRot_ = Multiply(MakeRotateXMatrix(pitch_), Multiply(MakeRotateYMatrix(yaw_), MakeRotateZMatrix(roll_)));

		// 各軸方向ベクトル(パン・ズーム・移動で共通利用)
		const Vector3 forward = Normalize(TransformNormal({ 0.0f, 0.0f, 1.0f }, matRot_));
		const Vector3 right = Normalize(TransformNormal({ 1.0f, 0.0f, 0.0f }, matRot_));
		const Vector3 up = Normalize(TransformNormal({ 0.0f, 1.0f, 0.0f }, matRot_));

		// MMB: pan / Ctrl+MMB: zoom(Blenderと同じ組み合わせ)
		if (input->PushMouseButton(2)) {
			bool ctrlPressed = input->PushKey(DIK_LCONTROL) || input->PushKey(DIK_RCONTROL);
			if (ctrlPressed) {
				// ズーム: 視線方向(forward)への前後移動
				translation_ += forward * (mouseMove.lY * zoomSpeed);
			} else {
				// パン
				translation_ += ((-mouseMove.lX * panSpeed) * right) + ((mouseMove.lY * panSpeed) * up);
			}
		}

		Matrix4x4 matTrans = MakeTranslateMatrix(translation_);
		Matrix4x4 worldMatrix = Multiply(matRot_, matTrans);
		viewMatrix_ = Inverse(worldMatrix);
	}
}// namespace EwanEngine