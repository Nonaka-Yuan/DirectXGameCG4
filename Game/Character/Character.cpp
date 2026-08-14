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
	const ActionTable* table = ActionTable::Acquire(modelName);
	action_.Initialize(table);

	// 技表に出てくる武器のうち、このモデルが実際に持っているものだけ覚える。
	// サーベルを書き出していないモデルでは一覧が空になり、持ち替えは何も起きない
	defaultWeapon_ = table->GetDefaultWeapon();
	CollectWeaponNames(*table);

	// 開幕の見た目を既定の武器に合わせる。currentWeapon_ は空なので必ず一度は通る
	ApplyWeapon(defaultWeapon_);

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
	context.hittables = meleeTargets_;
	context.target = aimTarget_;
	context.isRedLock = isRedLock_;
	context.isActionLocked = locomotion_.IsActionLocked();
	context.owner = this;

	// Action層を先に回す。硬直中の移動禁止もキャンセル成立も、
	// この後 Locomotion に渡す入力の形だけで表現される
	action_.Update(command, context);

	// 格闘の突進。技が要求したフレームだけ、この1フレームの速度を差し替える。
	// Locomotion は指示の出どころを知らないので、移動層と技層の分離は保たれる
	Vector3 advance;
	if (action_.GetAdvanceVelocity(advance)) {
		locomotion_.SetExternalVelocity(advance);
	}

	locomotion_.Update(action_.FilterCommand(command));

	// 技が要求する武器へ持ち替える。技中でなければ既定の武器に戻る
	const std::string& weapon = action_.GetCurrentWeapon();
	ApplyWeapon(weapon.empty() ? defaultWeapon_ : weapon);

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

void Character::CollectWeaponNames(const ActionTable& table) {
	weaponNames_.clear();
	if (!model_) {
		return;
	}

	auto add = [this](const std::string& name) {
		if (name.empty()) {
			return;
		}
		// モデルが持っていない武器は覚えない。書き出していないサーベルを毎回
		// 探しに行って警告を積み上げても意味がないため
		if (model_->FindSubMeshIndex(name) < 0) {
			return;
		}
		for (const std::string& known : weaponNames_) {
			if (known == name) {
				return;
			}
		}
		weaponNames_.push_back(name);
	};

	add(table.GetDefaultWeapon());
	for (size_t i = 0; i < table.GetCount(); ++i) {
		add(table.Get(i).weapon);
	}
}

void Character::ApplyWeapon(const std::string& weapon) {
	if (weapon == currentWeapon_) {
		return;
	}
	currentWeapon_ = weapon;

	// 技表に出てくる武器を全部隠してから、要求されたものだけ出す。
	// 該当のサブメッシュが無いモデルでは一覧が空なので、ここは素通りになる
	for (const std::string& name : weaponNames_) {
		model_->SetSubMeshVisible(name, name == weapon);
	}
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
