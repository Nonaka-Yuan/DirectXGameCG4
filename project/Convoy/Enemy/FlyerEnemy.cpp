#include "FlyerEnemy.h"
#include "Player.h"
#include <cmath>

using namespace MyMath;

namespace {
	/// <summary>画面の上端からどれだけ上で現れるか・どれだけ上まで去ったら消えるか</summary>
	constexpr float kOffscreenMargin = 2.0f;
	/// <summary>留まる位置にこれだけ近づいたら着いたとみなす</summary>
	constexpr float kArriveDistance = 0.1f;
}

void FlyerEnemy::OnSpawn(const EnemyContext& context) {
	// 置いた位置の真上、画面の上の外から出てくる
	side_ = (position_.x < context.player.GetPosition().x) ? -1.0f : 1.0f;
	position_.y = context.view.top + kOffscreenMargin;
	state_ = State::kEnter;
	timer_ = 0;
	shotsFired_ = 0;
}

Vector2 FlyerEnemy::HoverTarget(const EnemyContext& context) const {
	const Vector2& player = context.player.GetPosition();
	return { player.x + side_ * data_->hoverOffsetX, player.y + data_->hoverHeight };
}

void FlyerEnemy::Update(EnemyContext& context) {
	++timer_;

	switch (state_) {
	case State::kEnter: {
		// 留まる位置へ一定の速さで飛ぶ（プレイヤーが動けば行き先も動く）
		const Vector2 target = HoverTarget(context);
		const Vector2 toTarget = { target.x - position_.x, target.y - position_.y };
		const float distance = std::sqrt(toTarget.x * toTarget.x + toTarget.y * toTarget.y);
		if (distance <= data_->flySpeed || distance <= kArriveDistance) {
			position_ = target;
			state_ = State::kAttack;
			timer_ = 0;
		} else {
			position_.x += toTarget.x / distance * data_->flySpeed;
			position_.y += toTarget.y / distance * data_->flySpeed;
		}
		break;
	}

	case State::kAttack: {
		// 留まる位置に緩くついていきながら、予備動作のあと一定間隔で撃つ。
		// 撃ち始めたら高さは固定する（プレイヤーがジャンプしても上下しない）。横は追い続ける
		const Vector2 target = HoverTarget(context);
		position_.x += (target.x - position_.x) * data_->followRate;
		if (shotsFired_ == 0) {
			position_.y += (target.y - position_.y) * data_->followRate;
		}

		const int nextShotFrame = data_->windupFrames + shotsFired_ * data_->shotInterval;
		if (shotsFired_ < data_->shotCount && timer_ >= nextShotFrame) {
			// 撃った瞬間のプレイヤーの体の中心を狙う
			const Vector2 from = GetCenter();
			const Vector2 to = context.player.GetCenter();
			const Vector2 aim = { to.x - from.x, to.y - from.y };
			const float length = std::sqrt(aim.x * aim.x + aim.y * aim.y);
			if (length > 0.0f) {
				context.shots.push_back({ from, { aim.x / length * data_->bulletSpeed, aim.y / length * data_->bulletSpeed }, data_->bulletDamage });
			}
			++shotsFired_;
		}

		const int leaveFrame = data_->windupFrames + data_->shotCount * data_->shotInterval + data_->leaveDelay;
		if (shotsFired_ >= data_->shotCount && timer_ >= leaveFrame) {
			state_ = State::kLeave;
			timer_ = 0;
		}
		break;
	}

	case State::kLeave:
		// 来た側の斜め上へ去り、画面の上の外まで出たら消える
		position_.x += side_ * data_->leaveSpeed * 0.5f;
		position_.y += data_->leaveSpeed;
		if (position_.y > context.view.top + kOffscreenMargin) {
			Finish();
		}
		break;
	}
}
