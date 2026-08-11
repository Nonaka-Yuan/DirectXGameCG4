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
	status_.Initialize();

	// 技表は機体ごとに1つをキャッシュから借りる。フレームデータは体数によらず同一
	action_.Initialize(ActionTable::Acquire(modelName));

	// TODO(M4): Locomotion::State と ActionSystem::Phase ごとに再生クリップを
	// 切り替える対応表をここに置く。アニメーションはあくまで「状態の結果を見せるだけ」で、
	// 硬直やキャンセル可否の判断には絶対に使わないこと。
	model_->PlayAnimation("resources/" + modelName, modelName + ".glb");
}

void Character::Update(const Camera& camera) {
	// 無敵の消化とダウン値の回復。被弾判定より先に進めておく
	status_.Update();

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
	context.owner = this;

	// Action層を先に回す。硬直中の移動禁止もキャンセル成立も、
	// この後 Locomotion に渡す入力の形だけで表現される
	action_.Update(command, context);
	locomotion_.Update(action_.FilterCommand(command));

	// 起き上がった瞬間だけ無敵を張る。
	// 1v多数では、ここが起き攻めから抜ける唯一の逃げ道になる
	if (locomotion_.HasJustStoodUp()) {
		status_.OnStandUp();
	}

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

void Character::Revive() {
	status_.Initialize();
	locomotion_.Revive();
}

void Character::ApplyHit(const HitInfo& hit) {
	// ダメージ・ダウン値・補正の計算は Status、のけぞりの動きは Locomotion。
	// どちらになるか（よろけか強制ダウンか）を決めるのは受け側なので、
	// Status の判定結果をそのまま Locomotion へ流す
	Status::HitResult result = status_.ApplyHit(hit);
	if (!result.accepted) {
		return;
	}

	locomotion_.ApplyHitReaction(
		result.causedDown ? HitReaction::Down : HitReaction::Stagger,
		hit.direction,
		result.causedDefeat);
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
		status_.DrawImGui();
		ImGui::Separator();
		locomotion_.DrawImGui();
		ImGui::Separator();
		action_.DrawImGui();

		// 武器の出し分けに使う名前を確認・試行するための一覧。
		// Blenderのオブジェクト名がそのまま出るので、付け間違いにここで気づける
		if (model_ && model_->GetSubMeshCount() > 0) {
			if (ImGui::TreeNode("Sub Meshes")) {
				for (size_t i = 0; i < model_->GetSubMeshCount(); ++i) {
					bool visible = model_->IsSubMeshVisible(i);
					std::string label = model_->GetSubMeshName(i);
					if (label.empty()) {
						label = "(no name) " + std::to_string(i);
					}
					if (ImGui::Checkbox(label.c_str(), &visible)) {
						model_->SetSubMeshVisible(i, visible);
					}
				}
				ImGui::TreePop();
			}
		}

		ImGui::PopID();
	}
#endif
}
