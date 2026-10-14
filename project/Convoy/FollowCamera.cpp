#include "FollowCamera.h"
#include "Player.h"
#include "Stage.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>カメラが z = 0 の面を映すときの、画面の半分の幅・高さ（ワールド単位）</summary>
	Vector2 ViewHalfSize(const Camera& camera, float distance) {
		const float halfHeight = distance * std::tan(camera.fovAngleY * 0.5f);
		return { halfHeight * camera.aspectRatio, halfHeight };
	}

	/// <summary>value を [min, max] に収める。範囲が逆転している（ステージが画面より小さい）ときは fallback</summary>
	float ClampOrCenter(float value, float min, float max, float fallback) {
		if (min > max) {
			return fallback;
		}
		return std::clamp(value, min, max);
	}
}

void FollowCamera::Snap(Camera& camera, const Player& player, const Stage& stage) {
	Reset(player);
	ClampFocus(camera, stage);
	camera.translation_ = { focus_.x, focus_.y, -distance_ };
	camera.rotation_ = { 0.0f, 0.0f, 0.0f };
	camera.UpdateMatrix();
	camera.TransferMatrix();
}

void FollowCamera::Reset(const Player& player) {
	lookAhead_ = player.GetFacing() * lookAheadDistance_;
	focus_ = { player.GetPosition().x + lookAhead_, player.GetPosition().y + heightOffset_ };
}

void FollowCamera::UpdateFocus(const Player& player) {
	const Vector2& position = player.GetPosition();

	// --- 横: 先読みした位置が遊びの外に出た分だけ動かす ---
	lookAhead_ += (player.GetFacing() * lookAheadDistance_ - lookAhead_) * lookAheadRate_;
	const float desiredX = position.x + lookAhead_;
	if (desiredX > focus_.x + deadZoneHalfWidth_) {
		focus_.x = desiredX - deadZoneHalfWidth_;
	} else if (desiredX < focus_.x - deadZoneHalfWidth_) {
		focus_.x = desiredX + deadZoneHalfWidth_;
	}

	// --- 縦: 着地したときだけ合わせる ---
	const float desiredY = position.y + heightOffset_;
	if (player.IsGrounded()) {
		focus_.y = desiredY;
	}
	// 高く跳んだ・深く落ちたときは、画面から出ないように着地を待たずに追う
	if (desiredY > focus_.y + upLimit_) {
		focus_.y = desiredY - upLimit_;
	} else if (desiredY < focus_.y - downLimit_) {
		focus_.y = desiredY + downLimit_;
	}
}

void FollowCamera::ClampFocus(const Camera& camera, const Stage& stage) {
	const Vector2 half = ViewHalfSize(camera, distance_);
	// ステージが画面より狭いときは、横は真ん中、縦は下を揃える
	focus_.x = ClampOrCenter(focus_.x, half.x, stage.GetWorldWidth() - half.x, stage.GetWorldWidth() * 0.5f);
	focus_.y = ClampOrCenter(focus_.y, half.y, stage.GetWorldHeight() - half.y, half.y);
}

void FollowCamera::Update(Camera& camera, const Player& player, const Stage& stage) {
	UpdateFocus(player);
	ClampFocus(camera, stage);

	// 実際のカメラは、映したい位置へ毎フレーム残りの一定割合ずつ近づける（近いほどゆっくりになる）
	camera.translation_.x += (focus_.x - camera.translation_.x) * followRateX_;
	camera.translation_.y += (focus_.y - camera.translation_.y) * followRateY_;
	camera.translation_.z += (-distance_ - camera.translation_.z) * followRateZ_;
	camera.rotation_ = { 0.0f, 0.0f, 0.0f };
	camera.UpdateMatrix();
	camera.TransferMatrix();
}

void FollowCamera::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Camera");
	ImGui::Text("focus = (%.2f, %.2f)  lookAhead = %.2f", focus_.x, focus_.y, lookAhead_);
	ImGui::DragFloat("Distance", &distance_, 0.1f, 5.0f, 100.0f);
	ImGui::DragFloat("Dead zone half width", &deadZoneHalfWidth_, 0.05f, 0.0f, 10.0f);
	ImGui::DragFloat("Look ahead", &lookAheadDistance_, 0.05f, 0.0f, 10.0f);
	ImGui::DragFloat("Look ahead rate", &lookAheadRate_, 0.005f, 0.001f, 1.0f);
	ImGui::DragFloat("Height offset", &heightOffset_, 0.05f, -10.0f, 20.0f);
	ImGui::DragFloat("Up limit", &upLimit_, 0.05f, 0.0f, 20.0f);
	ImGui::DragFloat("Down limit", &downLimit_, 0.05f, 0.0f, 20.0f);
	ImGui::DragFloat("Follow rate X", &followRateX_, 0.005f, 0.001f, 1.0f);
	ImGui::DragFloat("Follow rate Y", &followRateY_, 0.005f, 0.001f, 1.0f);
	ImGui::DragFloat("Follow rate Z", &followRateZ_, 0.005f, 0.001f, 1.0f);
	ImGui::End();
#endif
}
