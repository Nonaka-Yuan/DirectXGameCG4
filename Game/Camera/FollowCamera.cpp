#include "FollowCamera.h"
#include "Game/Character/Character.h"
#include <algorithm>
#include <cmath>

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

	// --- 注視点の決定 ---
	Vector3 desiredFocus = interpolatedTarget_;
	if (target_) {
		desiredFocus = target_->GetWorldPosition();

		if (lockTarget_) {
			// 自機と対象の間に注視点を寄せて、両方を画面に収める。
			// 遠距離では寄せすぎると自機が画面外に出るので上限をかける
			Vector3 toLock = lockTarget_->GetWorldPosition() - desiredFocus;
			float distance = Length(toLock);
			if (distance > 0.001f) {
				float offset = (std::min)(distance * lockFocusRate_, lockFocusMaxOffset_);
				desiredFocus += Normalize(toLock) * offset;
			}
		}

		desiredFocus.y += heightOffset_;
		interpolatedTarget_ = Lerp(interpolatedTarget_, desiredFocus, followRate_);
	}

	// --- 回転 ---
	if (lockTarget_ && target_) {
		// ロック中は向きを操作させない。常に対象を正面に置く
		Vector3 toLock = lockTarget_->GetWorldPosition() - target_->GetWorldPosition();

		// 真横から重なるほど近づくと、わずかな座標の差で向きが半回転する。
		// 近すぎる間は今の向きを保つ（機体同士の押し合いと合わせた二重の歯止め）
		float horizontal = std::sqrt(toLock.x * toLock.x + toLock.z * toLock.z);
		if (horizontal > lockYawMinDistance_) {
			float desiredYaw = std::atan2(toLock.x, toLock.z);
			yaw_ = LerpShortAngle(yaw_, desiredYaw, lockYawRate_);
		}
	} else {
		yaw_ += command.look.x * rotateSpeed_;
	}

	// 見上げ・見下ろしはロック中でも手動で調整できるままにしておく
	pitch_ -= command.look.y * rotateSpeed_;
	pitch_ = std::clamp(pitch_, kPitchMin, kPitchMax);

	// --- カメラ位置 ---
	// 注視点は「対象側へ寄せた点」で、しかも自機に遅れて追従している。
	// そのぶんを足し引きして、**自機からカメラまでの距離を一定に保つ**
	float backDistance = distance_;
	if (keepPlayerDistance_ && target_) {
		Vector3 toFocus = interpolatedTarget_ - target_->GetWorldPosition();
		// 前方向への成分だけを見る。横やY方向のずれは画面内の位置の話で、奥行きではない
		float forwardOffset = toFocus.x * std::sin(yaw_) + toFocus.z * std::cos(yaw_);
		backDistance = (std::max)(distance_ + forwardOffset, kMinBackDistance);
	}

	// rotation_ は Rx * Ry の順で適用されるため、同じ順で後方ベクトルを回す
	Matrix4x4 rotateMatrix = Multiply(MakeRotateXMatrix(pitch_), MakeRotateYMatrix(yaw_));
	Vector3 offset = TransformNormal({ 0.0f, 0.0f, -backDistance }, rotateMatrix);

	camera_->rotation_ = { pitch_, yaw_, 0.0f };
	camera_->translation_ = interpolatedTarget_ + offset;

	camera_->UpdateViewMatrix();
	camera_->TransferMatrix();
}

void FollowCamera::DrawImGui() {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader("Follow Camera")) {
		ImGui::Text("Mode : %s", lockTarget_ ? "Lock On" : "Free");
		ImGui::DragFloat("Distance", &distance_, 0.1f, 1.0f, 100.0f);
		ImGui::DragFloat("Height Offset", &heightOffset_, 0.1f, -10.0f, 30.0f);
		ImGui::SliderFloat("Follow Rate", &followRate_, 0.01f, 1.0f);
		ImGui::SliderFloat("Rotate Speed", &rotateSpeed_, 0.005f, 0.2f);

		ImGui::Checkbox("Keep Player Distance", &keepPlayerDistance_);
		ImGui::SameLine();
		ImGui::TextDisabled("(off = camera sits behind the focus)");

		ImGui::SeparatorText("Lock On");
		ImGui::SliderFloat("Lock Yaw Rate", &lockYawRate_, 0.01f, 1.0f);
		ImGui::SliderFloat("Lock Focus Rate", &lockFocusRate_, 0.0f, 1.0f);
		ImGui::DragFloat("Lock Focus Max", &lockFocusMaxOffset_, 0.5f, 0.0f, 200.0f);
		ImGui::DragFloat("Lock Yaw Min Distance", &lockYawMinDistance_, 0.1f, 0.0f, 30.0f);

		ImGui::Text("Yaw: %.2f  Pitch: %.2f", yaw_, pitch_);
		if (target_) {
			// 実際に自機からどれだけ離れているか。Keep Player Distance の効きを見る用
			MyMath::Vector3 toCamera = camera_->translation_ - target_->GetWorldPosition();
			ImGui::Text("Player distance: %.1f", Length(toCamera));
		}
	}
#endif
}
