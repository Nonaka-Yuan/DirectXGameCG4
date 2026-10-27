#include "Enemy.h"
#include "BossEnemy.h"
#include "FlyerEnemy.h"
#include "WalkerEnemy.h"
#include "../Player.h"
#include "Sound/SoundPlayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>ダメージを受けてから次に受けられるまでのフレーム数</summary>
	constexpr int kHitCooldownFrames = 8;
	/// <summary>当たったときに白く光る長さ</summary>
	constexpr int kFlashFrames = 4;
	/// <summary>モデルを光らせる色。テクスチャに掛かるので、白（1）では変わらない。1 より大きくして明るくする</summary>
	constexpr Vector4 kModelFlashColor = { 2.5f, 2.5f, 2.5f, 1.0f };
}

void Enemy::Initialize(const EnemyData& data, const Vector2& position) {
	data_ = &data;
	position_ = position;
	velocity_ = { 0.0f, 0.0f };
	hp_ = data.hp;
	hitCooldown_ = 0;
	flashTimer_ = 0;
	isFinished_ = false;
	wasDefeated_ = false;
	bodyColor_ = data.color;
	transform_.Initialize();
	color_.Initialize();
	color_.SetColor(data.color);

	// モデルがあれば読む（同じモデルは2体目から読み込み済みのものを使う）。クリップも同じファイル
	if (!data.model.name.empty()) {
		model_ = Model::CreateFromGLTF(data.model.name);
		modelTransform_.Initialize();
		animationDirectory_ = "resources/" + data.model.name;
		animationFile_ = data.model.name + ".glb";
		ShowWeapon(data.model.defaultWeapon);
		// 待機のクリップがあれば出てきたときから流しておく（ボスなどは自分の Update で別のクリップに切り替える）
		if (!data.model.Clip("idle").empty()) {
			PlayClip("idle", true, data.model.idleSpeed);
		}
	}
	isAimFresh_ = true;
	UpdateAim(nullptr, true);
	UpdateTransforms();
}

void Enemy::UpdateAim(const EnemyContext* context, bool first) {
	const EnemyModelData& spec = data_->model;
	if (spec.aim.empty()) {
		return;
	}
	float target = spec.aimDegrees * std::numbers::pi_v<float> / 180.0f;
	if (spec.aim == "player") {
		if (!context) {
			return;
		}
		const Vector2 playerCenter = context->player.GetCenter();
		const Vector2 center = GetCenter();
		const Vector2 to = { playerCenter.x - center.x, playerCenter.y - center.y };
		if (to.x == 0.0f && to.y == 0.0f) {
			return;
		}
		target = std::atan2(to.y, to.x);
	}
	if (first || isAimFresh_ || spec.aimTurnDegrees <= 0.0f) {
		aimAngle_ = target;
		isAimFresh_ = false;
		return;
	}
	// 近いほうの回り方で、1フレームに aimTurnDegrees まで
	constexpr float kPi = std::numbers::pi_v<float>;
	float diff = std::remainder(target - aimAngle_, 2.0f * kPi);
	const float step = spec.aimTurnDegrees * kPi / 180.0f;
	diff = std::clamp(diff, -step, step);
	aimAngle_ = std::remainder(aimAngle_ + diff, 2.0f * kPi);
}

void Enemy::UpdateTransforms() {
	// 球: 当たりの四角に合わせた楕円（球の半径を1として、スケール＝半分の大きさ）
	const Vector2 center = GetCenter();
	transform_.scale_ = { data_->halfSize.x, data_->halfSize.y, 1.0f };
	transform_.translation_ = { center.x, center.y, 0.0f };
	transform_.UpdateMatrix();
	transform_.TransferMatrix();

	// モデル: 足元を位置に合わせ、向いている側へ回す
	if (model_) {
		const EnemyModelData& spec = data_->model;
		const float yaw = spec.yawRightDegrees * std::numbers::pi_v<float> / 180.0f;
		modelTransform_.scale_ = { spec.scale, spec.scale, spec.scale };
		if (spec.aim.empty()) {
			modelTransform_.rotation_ = { 0.0f, modelFacing_ > 0.0f ? yaw : -yaw, 0.0f };
			modelTransform_.translation_ = { position_.x, position_.y + spec.footOffset * spec.scale, 0.0f };
		} else {
			// 前（+Z）を Y まわりに 90 度で右（+X）へ向けてから、Z まわりに狙う角度だけ回す
			modelTransform_.rotation_ = { 0.0f, std::numbers::pi_v<float> * 0.5f, aimAngle_ };
			const Vector2 forward = { std::cos(aimAngle_), std::sin(aimAngle_) };
			const float pivot = spec.aimPivot * spec.scale;
			modelTransform_.translation_ = { center.x - forward.x * pivot, center.y - forward.y * pivot, 0.0f };
		}
		modelTransform_.UpdateMatrix();
	}
}

void Enemy::UpdateCommon(const EnemyContext& context) {
	const Camera& camera = context.camera;
	UpdateAim(&context, false);
	if (hitCooldown_ > 0) {
		--hitCooldown_;
	}
	if (flashTimer_ > 0) {
		--flashTimer_;
	}
	// 当たった直後は白く光らせる。それ以外は今の体の色（派生クラスが予兆で変えることがある）
	const bool isFlashing = flashTimer_ > 0;
	color_.SetColor(isFlashing ? Vector4{ 1.0f, 1.0f, 1.0f, 1.0f } : bodyColor_);

	UpdateTransforms();
	if (model_) {
		model_->SetColor(isFlashing ? kModelFlashColor : bodyColor_);
		model_->Update(modelTransform_, camera);
	}
}

void Enemy::Draw(Model& sphere, const Camera& camera) {
	if (model_) {
		model_->Draw(modelTransform_, camera);
	} else {
		sphere.Draw(transform_, camera, &color_);
	}
}

void Enemy::PlayClip(const std::string& key, bool loop, float speed, bool restart) {
	if (!model_) {
		return;
	}
	const std::string& clip = data_->model.Clip(key);
	if (clip.empty()) {
		return;
	}
	model_->SetAnimationSpeed(speed);
	model_->PlayAnimation(animationDirectory_, animationFile_, clip,
		loop ? Model::AnimationPlayback::Loop : Model::AnimationPlayback::Once);
	if (restart) {
		model_->RestartAnimation();
	}
}

void Enemy::SetClipSpeed(float speed) {
	if (model_) {
		model_->SetAnimationSpeed(speed);
	}
}

void Enemy::ShowWeapon(const std::string& name) {
	if (!model_) {
		return;
	}
	const EnemyModelData& spec = data_->model;
	for (const std::string* weapon : { &spec.meleeWeapon, &spec.shotWeapon, &spec.defaultWeapon }) {
		if (!weapon->empty()) {
			model_->SetSubMeshVisible(*weapon, *weapon == name);
		}
	}
}

bool Enemy::TryGetMuzzle(Vector2& out) const {
	if (!model_ || data_->model.muzzleJoint.empty()) {
		return false;
	}
	Matrix4x4 joint;
	if (!model_->TryGetJointMatrix(data_->model.muzzleJoint, joint)) {
		return false;
	}
	const Matrix4x4 world = joint * modelTransform_.matWorld_;
	out = { world.m[3][0] + modelFacing_ * data_->model.muzzleForward * data_->model.scale, world.m[3][1] };
	return true;
}

void Enemy::TakeDamage(int damage) {
	if (!CanBeHit()) {
		return;
	}
	hp_ -= damage;
	SoundPlayer::GetInstance()->Play(hp_ > 0 ? "se_enemy_hit" : (IsBoss() ? "se_boss_down" : "se_enemy_down"));
	hitCooldown_ = kHitCooldownFrames;
	flashTimer_ = kFlashFrames;
	color_.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
	if (hp_ <= 0) {
		hp_ = 0;
		wasDefeated_ = true;
		Finish();
	}
}

std::unique_ptr<Enemy> CreateEnemy(const EnemyData& data, const Vector2& position) {
	std::unique_ptr<Enemy> enemy;
	switch (data.behavior) {
	case EnemyBehavior::kWalker:
		enemy = std::make_unique<WalkerEnemy>();
		break;
	case EnemyBehavior::kFlyer:
		enemy = std::make_unique<FlyerEnemy>();
		break;
	case EnemyBehavior::kBoss:
		enemy = std::make_unique<BossEnemy>();
		break;
	}
	enemy->Initialize(data, position);
	return enemy;
}
