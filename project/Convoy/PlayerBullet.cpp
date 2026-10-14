#include "PlayerBullet.h"

using namespace EwanEngine;

void PlayerBullet::Initialize() {
	transform_.Initialize();
	velocityX_ = 0.0f;
	lifeTimer_ = 0;
}

void PlayerBullet::Fire(const MyMath::Vector3& position, float velocityX, int lifeFrames, float scale) {
	transform_.translation_ = position;
	transform_.scale_ = { scale, scale, scale };
	velocityX_ = velocityX;
	lifeTimer_ = lifeFrames;
}

void PlayerBullet::Update() {
	if (!IsActive()) {
		return;
	}
	transform_.translation_.x += velocityX_;
	--lifeTimer_;
	transform_.UpdateMatrix();
	transform_.TransferMatrix();
}

void PlayerBullet::Draw(Model& model, const Camera& camera) {
	if (!IsActive()) {
		return;
	}
	model.Draw(transform_, camera);
}
