#include "Enemy.h"
#include "BossEnemy.h"
#include "FlyerEnemy.h"
#include "WalkerEnemy.h"

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>ダメージを受けてから次に受けられるまでのフレーム数</summary>
	constexpr int kHitCooldownFrames = 8;
	/// <summary>当たったときに白く光る長さ</summary>
	constexpr int kFlashFrames = 4;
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
	UpdateCommon();
}

void Enemy::UpdateCommon() {
	if (hitCooldown_ > 0) {
		--hitCooldown_;
	}
	if (flashTimer_ > 0) {
		--flashTimer_;
	}
	// 当たった直後は白く光らせる。それ以外は今の体の色（派生クラスが予兆で変えることがある）
	color_.SetColor(flashTimer_ > 0 ? Vector4{ 1.0f, 1.0f, 1.0f, 1.0f } : bodyColor_);

	// 見た目は当たりの四角に合わせた楕円（球の半径を1として、スケール＝半分の大きさ）。リソース作成前の仮
	const Vector2 center = GetCenter();
	transform_.scale_ = { data_->halfSize.x, data_->halfSize.y, 1.0f };
	transform_.translation_ = { center.x, center.y, 0.0f };
	transform_.UpdateMatrix();
	transform_.TransferMatrix();
}

void Enemy::Draw(Model& model, const Camera& camera) {
	model.Draw(transform_, camera, &color_);
}

void Enemy::TakeDamage(int damage) {
	if (!CanBeHit()) {
		return;
	}
	hp_ -= damage;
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
