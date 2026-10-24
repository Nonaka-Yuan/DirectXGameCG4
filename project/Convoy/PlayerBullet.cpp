#include "PlayerBullet.h"
#include <algorithm>
#include <cmath>

using namespace EwanEngine;
using namespace MyMath;

void PlayerBullet::Initialize() {
	coreTransform_.Initialize();
	glowTransform_.Initialize();
	haloTransform_.Initialize();
	for (WorldTransform& transform : trailTransforms_) {
		transform.Initialize();
	}
	velocityX_ = 0.0f;
	lifeTimer_ = 0;
	age_ = 0;
}

void PlayerBullet::Fire(const Vector3& position, float velocityX, int lifeFrames, float radius) {
	position_ = position;
	radius_ = radius;
	velocityX_ = velocityX;
	lifeTimer_ = lifeFrames;
	age_ = 0;
	// 撃った瞬間は残像も銃口に重ねておく（後ろへ伸びていくように見える）
	history_.fill(position);
}

void PlayerBullet::Place(WorldTransform& transform, const Vector3& position, float radius) {
	transform.scale_ = { radius, radius, radius };
	transform.translation_ = position;
	transform.UpdateMatrix();
	transform.TransferMatrix();
}

void PlayerBullet::Update(const PlayerBulletLook& look) {
	if (!IsActive()) {
		return;
	}
	// 動く前の位置を覚えて、残像に使う
	for (int i = kHistory - 1; i > 0; --i) {
		history_[i] = history_[i - 1];
	}
	history_[0] = position_;

	position_.x += velocityX_;
	--lifeTimer_;
	++age_;

	// 撃った瞬間は小さく、数フレームでふくらむ。光はゆっくり脈打つ
	const float pop = (look.popFrames > 0) ? (std::min)(1.0f, 0.4f + 0.6f * static_cast<float>(age_) / static_cast<float>(look.popFrames)) : 1.0f;
	const float pulse = 1.0f + look.pulseAmount * std::sin(static_cast<float>(age_) * look.pulseSpeed);
	const float pulseHalo = 1.0f + look.pulseAmount * 1.5f * std::sin(static_cast<float>(age_) * look.pulseSpeed * 0.7f + 1.0f);
	const float r = radius_ * pop;

	Place(coreTransform_, position_, r * look.coreScale);
	Place(glowTransform_, position_, r * look.glowScale * pulse);
	Place(haloTransform_, position_, r * look.haloScale * pulseHalo);
	for (int i = 0; i < kTrailCount; ++i) {
		// 後ろの残像ほど小さく
		const float shrink = 1.0f - static_cast<float>(i) / static_cast<float>(kTrailCount + 1);
		Place(trailTransforms_[i], history_[(i + 1) * kTrailSpacing - 1], r * look.trailScale * shrink);
	}
}

void PlayerBullet::Draw(const PlayerBulletLook& look, const Camera& camera) {
	if (!IsActive()) {
		return;
	}
	// 後ろの残像 → 芯 → 内側の光 → 外側のにじみ の順（加算合成の球は内側から外側へ）
	for (int i = kTrailCount - 1; i >= 0; --i) {
		look.glowModel->Draw(trailTransforms_[i], camera, &look.trailColors[i]);
	}
	look.coreModel->Draw(coreTransform_, camera, look.coreColor);
	look.glowModel->Draw(glowTransform_, camera, look.glowColor);
	look.glowModel->Draw(haloTransform_, camera, look.haloColor);
}
