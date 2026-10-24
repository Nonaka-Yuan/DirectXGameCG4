#include "PlayerBullet.h"

using namespace EwanEngine;
using namespace MyMath;

void PlayerBullet::Initialize() {
	orb_.Initialize();
	velocityX_ = 0.0f;
	lifeTimer_ = 0;
}

void PlayerBullet::Fire(const Vector3& position, float velocityX, int lifeFrames, float radius) {
	position_ = position;
	radius_ = radius;
	velocityX_ = velocityX;
	lifeTimer_ = lifeFrames;
	orb_.Reset(position);
}

void PlayerBullet::Update(const EnergyOrbLook& look) {
	if (!IsActive()) {
		return;
	}
	position_.x += velocityX_;
	--lifeTimer_;
	orb_.Update(position_, radius_, look);
}

void PlayerBullet::Draw(const EnergyOrbLook& look, const Camera& camera) {
	if (!IsActive()) {
		return;
	}
	orb_.Draw(look, camera);
}
