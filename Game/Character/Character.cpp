#include "Character.h"
#include <cassert>

using namespace EwanEngine;
using namespace MyMath;

void Character::Initialize(Model* model, IController* controller, const Vector3& position) {
	assert(model);
	assert(controller);

	model_ = model;
	controller_ = controller;

	worldTransform_.Initialize();
	worldTransform_.translation_ = position;

	locomotion_.Initialize(position);

	// TODO(M1): Locomotion::State ごとに再生クリップを切り替える対応表をここに置く。
	// アニメーションはあくまで「状態の結果を見せるだけ」で、
	// 硬直やキャンセル可否の判断には絶対に使わないこと。
	model_->PlayAnimation("resources/OO_run", "OO_run.glb");
}

void Character::Update(const Camera& camera) {
	// 入力の生成 → 移動の解決 → 見た目への反映、の一方通行を守る
	controller_->Update();
	locomotion_.Update(controller_->GetCommand());

	worldTransform_.translation_ = locomotion_.GetPosition();
	worldTransform_.rotation_.y = locomotion_.GetFacingYaw() + kModelYawOffset;
	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();

	if (model_) {
		model_->Update(worldTransform_, camera);
	}
}

void Character::Draw(const Camera& camera) {
	if (model_) {
		model_->Draw(worldTransform_, camera);
	}
}

Vector3 Character::GetWorldPosition() const {
	return {
		worldTransform_.matWorld_.m[3][0],
		worldTransform_.matWorld_.m[3][1],
		worldTransform_.matWorld_.m[3][2]
	};
}

void Character::DrawImGui(const char* label) {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader(label)) {
		ImGui::PushID(label);
		locomotion_.DrawImGui();
		ImGui::PopID();
	}
#endif
}
