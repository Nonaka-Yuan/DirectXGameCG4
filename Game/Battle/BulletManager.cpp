#include "BulletManager.h"
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>方向ベクトルが「向きあり」とみなせるかの下限</summary>
	constexpr float kDirectionEpsilon = 0.0001f;
}

void BulletManager::Initialize() {
	model_ = Model::CreateSphere();
	for (WorldTransform& transform : transforms_) {
		transform.Initialize();
	}
	Clear();
}

void BulletManager::Clear() {
	for (Bullet& bullet : bullets_) {
		bullet.alive = false;
	}
	activeCount_ = 0;
}

bool BulletManager::Fire(const Vector3& position, const Vector3& direction,
	const BulletSpec& spec, const ITargetProvider* target, float damage, float downValue) {

	float length = Length(direction);
	if (length <= kDirectionEpsilon) {
		return false; // 向きが決まらない弾は撃たない
	}

	for (Bullet& bullet : bullets_) {
		if (bullet.alive) {
			continue;
		}

		bullet.alive = true;

		bullet.position = position;
		bullet.direction = direction * (1.0f / length);
		bullet.speed = spec.speed;
		bullet.radius = spec.radius;
		bullet.lifeFrames = spec.lifeFrames;
		bullet.elapsedFrames = 0;
		bullet.homing = spec.homing;
		bullet.target = target;
		bullet.damage = damage;
		bullet.downValue = downValue;

		++activeCount_;
		return true;
	}

	// 撃てなかったことを黙って握り潰す。弾数制限がある以上ここに来るのは異常だが、
	// 落とすほどでもないので上限に張り付いたまま継続する
	return false;
}

void BulletManager::Update() {
	activeCount_ = 0;

	for (Bullet& bullet : bullets_) {
		if (!bullet.alive) {
			continue;
		}

		++bullet.elapsedFrames;
		if (bullet.elapsedFrames >= bullet.lifeFrames) {
			// M2では当たり判定を入れないので、弾が消えるのは寿命だけです
			bullet.alive = false;
			continue;
		}

		// 誘導。目標へ向かうベクトルへ少しずつ寄せる
		if (bullet.homing > 0.0f && bullet.target) {
			Vector3 toTarget = bullet.target->GetCenterPosition() - bullet.position;
			float distance = Length(toTarget);
			if (distance > kDirectionEpsilon) {
				Vector3 desired = toTarget * (1.0f / distance);
				bullet.direction = Normalize(Lerp(bullet.direction, desired, bullet.homing));
			}
		}

		bullet.position += bullet.direction * bullet.speed;
		++activeCount_;
	}
}

void BulletManager::Draw(const Camera& camera) {
	if (!model_) {
		return;
	}

	for (size_t i = 0; i < bullets_.size(); ++i) {
		const Bullet& bullet = bullets_[i];
		if (!bullet.alive) {
			continue;
		}

		WorldTransform& transform = transforms_[i];
		transform.translation_ = bullet.position;
		transform.scale_ = { bullet.radius, bullet.radius, bullet.radius };
		transform.UpdateMatrix();
		transform.TransferMatrix();

		model_->Draw(transform, camera);
	}
}

void BulletManager::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("Bullets : %d / %d", activeCount_, kMaxBullets);
#endif
}
