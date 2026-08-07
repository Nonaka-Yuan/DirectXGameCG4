#include "Character.h"
#include <cassert>

using namespace EwanEngine;
using namespace MyMath;

void Character::Initialize(const std::string& modelName, IController* controller, const Vector3& position) {
	assert(controller);

	controller_ = controller;

	// 1体につき1インスタンス。共有するとアニメーション時刻まで共有されてしまう
	model_ = Model::CreateFromGLTF(modelName);
	assert(model_);

	worldTransform_.Initialize();
	worldTransform_.translation_ = position;

	locomotion_.Initialize(position);

	// 技表は機体ごとに1つをキャッシュから借りる。フレームデータは体数によらず同一
	action_.Initialize(ActionTable::Acquire(modelName));

	// TODO(M4): Locomotion::State と ActionSystem::Phase ごとに再生クリップを
	// 切り替える対応表をここに置く。アニメーションはあくまで「状態の結果を見せるだけ」で、
	// 硬直やキャンセル可否の判断には絶対に使わないこと。
	model_->PlayAnimation("resources/" + modelName, modelName + ".glb");
}

void Character::Update(const Camera& camera) {
	// ブースト中は2度押ししてもBDを出し直せないので、単押しか判定する猶予を待つ意味がない。
	// ここで判定を切って、押した瞬間に慣性ジャンプが出るようにする
	controller_->SetJumpDoubleTapEnabled(locomotion_.GetState() != Locomotion::State::BoostDash);

	// 入力の生成 → 技の解決 → 移動の解決 → 見た目への反映、の一方通行を守る
	controller_->Update();
	const InputCommand& command = controller_->GetCommand();

	ActionSystem::Context context;
	context.position = locomotion_.GetPosition();
	context.facingYaw = locomotion_.GetFacingYaw();
	context.bullets = bullets_;
	context.target = aimTarget_;
	context.isRedLock = isRedLock_;
	context.isActionLocked = locomotion_.IsActionLocked();

	// Action層を先に回す。硬直中の移動禁止もキャンセル成立も、
	// この後 Locomotion に渡す入力の形だけで表現される
	action_.Update(command, context);
	locomotion_.Update(action_.FilterCommand(command));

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

Vector3 Character::GetCenterPosition() const {
	Vector3 position = GetWorldPosition();
	position.y += kCenterHeight;
	return position;
}

void Character::DrawImGui(const char* label) {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader(label)) {
		ImGui::PushID(label);
		locomotion_.DrawImGui();
		ImGui::Separator();
		action_.DrawImGui();
		ImGui::PopID();
	}
#endif
}
