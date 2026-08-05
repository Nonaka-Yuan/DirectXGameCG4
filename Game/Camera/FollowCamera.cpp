#include "FollowCamera.h"
#include "Game/Character/Character.h"
#include <algorithm>

using namespace EwanEngine;
using namespace MyMath;

void FollowCamera::Initialize(Camera* camera) {
	// カメラ本体（定数バッファ）の所有と初期化はシーン側の責務
	camera_ = camera;
}

void FollowCamera::Update(const InputCommand& command) {
	if (!camera_) {
		return;
	}

	// --- 回転 ---
	yaw_ += command.look.x * rotateSpeed_;
	pitch_ -= command.look.y * rotateSpeed_;
	pitch_ = std::clamp(pitch_, kPitchMin, kPitchMax);

	// --- 注視点 ---
	if (target_) {
		Vector3 desired = target_->GetWorldPosition();
		desired.y += heightOffset_;
		interpolatedTarget_ = Lerp(interpolatedTarget_, desired, followRate_);
	}

	// --- カメラ位置 ---
	// rotation_ は Rx * Ry の順で適用されるため、同じ順で後方ベクトルを回す
	Matrix4x4 rotateMatrix = Multiply(MakeRotateXMatrix(pitch_), MakeRotateYMatrix(yaw_));
	Vector3 offset = TransformNormal({ 0.0f, 0.0f, -distance_ }, rotateMatrix);

	camera_->rotation_ = { pitch_, yaw_, 0.0f };
	camera_->translation_ = interpolatedTarget_ + offset;

	camera_->UpdateViewMatrix();
	camera_->TransferMatrix();
}

void FollowCamera::DrawImGui() {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader("Follow Camera")) {
		ImGui::DragFloat("Distance", &distance_, 0.1f, 1.0f, 100.0f);
		ImGui::DragFloat("Height Offset", &heightOffset_, 0.1f, -10.0f, 30.0f);
		ImGui::SliderFloat("Follow Rate", &followRate_, 0.01f, 1.0f);
		ImGui::SliderFloat("Rotate Speed", &rotateSpeed_, 0.005f, 0.2f);
		ImGui::Text("Yaw: %.2f  Pitch: %.2f", yaw_, pitch_);
	}
#endif
}
