#include "WalkerEnemy.h"
#include "Player.h"
#include "Stage.h"

using namespace MyMath;

namespace {
	/// <summary>ステージの下端からこれだけ落ちたら消す</summary>
	constexpr float kFallLimit = 10.0f;
	/// <summary>足場の端を調べるとき、体の前端からどれだけ先・足元からどれだけ下を見るか</summary>
	constexpr float kEdgeProbe = 0.05f;
}

void WalkerEnemy::OnSpawn(const EnemyContext& context) {
	direction_ = (context.player.GetPosition().x < position_.x) ? -1.0f : 1.0f;
}

void WalkerEnemy::Update(EnemyContext& context) {
	const Vector2& half = data_->halfSize;

	velocity_.x = direction_ * data_->walkSpeed;
	velocity_.y -= data_->gravity;
	if (velocity_.y < -data_->maxFallSpeed) {
		velocity_.y = -data_->maxFallSpeed;
	}

	Vector2 center = GetCenter();
	const Stage::CollisionResult hit = context.stage.MoveAndCollide(center, half, velocity_);
	position_ = { center.x, center.y - half.y };

	if (hit.hitLeft || hit.hitRight) {
		direction_ = -direction_;
	} else if (data_->turnAtEdge && hit.hitFloor) {
		// 一歩先の足元に床が無ければ折り返す
		const float frontX = position_.x + direction_ * (half.x + kEdgeProbe);
		if (!context.stage.IsSolid(Stage::ToTile(frontX), Stage::ToTile(position_.y - kEdgeProbe))) {
			direction_ = -direction_;
		}
	}

	if (position_.y < -kFallLimit) {
		Finish();
	}
}
