#include "LockOnSystem.h"
#include "Game/Character/Character.h"
#include <algorithm>
#include <cmath>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>候補として扱えないほど近い距離（0除算よけ）</summary>
	constexpr float kMinDistance = 0.001f;
}

void LockOnSystem::Initialize(const Character* owner) {
	owner_ = owner;
	candidates_.clear();
	target_ = nullptr;
}

void LockOnSystem::SetCandidates(const std::vector<Character*>& candidates) {
	candidates_ = candidates;

	// 差し替えで消えた相手を掴んだままにしない
	if (target_ && std::find(candidates_.begin(), candidates_.end(), target_) == candidates_.end()) {
		target_ = nullptr;
	}
}

void LockOnSystem::Update(const InputCommand& command, const Camera& camera) {
	if (!owner_ || candidates_.empty()) {
		target_ = nullptr;
		return;
	}

	std::vector<Character*> sorted = SortByScore(camera);
	if (sorted.empty()) {
		target_ = nullptr;
		return;
	}

	if (command.targetSwitchTrigger) {
		// スコア順の「次の相手」へ回す。同じ順序で回るので手癖がつきやすい
		auto current = std::find(sorted.begin(), sorted.end(), target_);
		if (current == sorted.end()) {
			target_ = sorted.front();
		} else {
			size_t nextIndex = (static_cast<size_t>(current - sorted.begin()) + 1) % sorted.size();
			target_ = sorted[nextIndex];
		}
	} else if (!target_) {
		// 未ロック時のみ自動選定する。
		// 毎フレーム最良を選び直すと、敵が交差するたびに勝手に乗り換えて操作不能になる
		target_ = sorted.front();
	}

	UpdateTargetInfo();
}

void LockOnSystem::UpdateTargetInfo() {
	if (!target_ || !owner_) {
		return;
	}

	Vector3 toTarget = target_->GetWorldPosition() - owner_->GetWorldPosition();
	targetDistance_ = Length(toTarget);

	// 向きは水平成分だけで求める（見上げても機体は傾かない）
	if (std::abs(toTarget.x) > kMinDistance || std::abs(toTarget.z) > kMinDistance) {
		targetYaw_ = std::atan2(toTarget.x, toTarget.z);
	}
}

float LockOnSystem::EvaluateScore(const Character* candidate, const Camera& camera) const {
	Vector3 toTarget = candidate->GetCenterPosition() - owner_->GetWorldPosition();
	float distance = Length(toTarget);
	if (distance < kMinDistance) {
		return 0.0f;
	}

	// カメラの前方ベクトル。rotation_ は Rx * Ry の順で適用される
	Matrix4x4 rotateMatrix = Multiply(MakeRotateXMatrix(camera.rotation_.x), MakeRotateYMatrix(camera.rotation_.y));
	Vector3 cameraForward = TransformNormal({ 0.0f, 0.0f, 1.0f }, rotateMatrix);

	Vector3 toTargetFromCamera = candidate->GetCenterPosition() - camera.translation_;
	float cameraDistance = Length(toTargetFromCamera);
	if (cameraDistance < kMinDistance) {
		return 0.0f;
	}

	float cosAngle = std::clamp(Dot(Normalize(toTargetFromCamera), cameraForward), -1.0f, 1.0f);
	float angle = std::acos(cosAngle);

	// 画面中心に近いほど、かつ自機に近いほど小さくなる
	return angle + distance * parameters_.distanceWeight;
}

std::vector<Character*> LockOnSystem::SortByScore(const Camera& camera) const {
	std::vector<Character*> result;
	result.reserve(candidates_.size());

	for (Character* candidate : candidates_) {
		if (!candidate) {
			continue;
		}
		float distance = Length(candidate->GetWorldPosition() - owner_->GetWorldPosition());
		if (distance > parameters_.searchDistance) {
			continue;
		}
		result.push_back(candidate);
	}

	std::sort(result.begin(), result.end(), [this, &camera](const Character* a, const Character* b) {
		return EvaluateScore(a, camera) < EvaluateScore(b, camera);
		});

	return result;
}

void LockOnSystem::DrawImGui() {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader("Lock On")) {
		ImGui::Text("Candidates : %d", static_cast<int>(candidates_.size()));
		if (target_) {
			ImGui::Text("Distance   : %.1f", targetDistance_);
			ImGui::Text("Yaw        : %.2f rad", targetYaw_);
			ImGui::TextColored(
				IsRedLock() ? ImVec4(1.0f, 0.3f, 0.3f, 1.0f) : ImVec4(0.4f, 1.0f, 0.4f, 1.0f),
				IsRedLock() ? "RED LOCK" : "GREEN LOCK");
		} else {
			ImGui::TextDisabled("No target");
		}

		ImGui::DragFloat("Red Lock Distance", &parameters_.redLockDistance, 1.0f, 1.0f, 500.0f);
		ImGui::DragFloat("Search Distance", &parameters_.searchDistance, 1.0f, 1.0f, 1000.0f);
		ImGui::DragFloat("Distance Weight", &parameters_.distanceWeight, 0.0005f, 0.0f, 0.1f, "%.4f");
	}
#endif
}
