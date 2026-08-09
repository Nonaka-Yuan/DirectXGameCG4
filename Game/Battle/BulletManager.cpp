#include "BulletManager.h"
#include <algorithm>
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

void BulletManager::SetTargets(const std::vector<IHittable*>& targets) {
	targets_ = targets;
}

bool BulletManager::Fire(const FireRequest& request) {
	float length = Length(request.direction);
	if (length <= kDirectionEpsilon) {
		return false; // 向きが決まらない弾は撃たない
	}

	for (Bullet& bullet : bullets_) {
		if (bullet.alive) {
			continue;
		}

		bullet.alive = true;

		bullet.position = request.position;
		bullet.previousPosition = request.position;
		bullet.direction = request.direction * (1.0f / length);
		bullet.speed = request.spec.speed;
		bullet.radius = request.spec.radius;
		bullet.lifeFrames = request.spec.lifeFrames;
		bullet.elapsedFrames = 0;
		bullet.homing = request.spec.homing;
		bullet.target = request.target;
		bullet.owner = request.owner;
		bullet.damage = request.damage;
		bullet.downValue = request.downValue;
		bullet.reaction = request.causesDown ? HitReaction::Down : HitReaction::Stagger;

		++activeCount_;
		return true;
	}

	// 撃てなかったことを黙って握り潰す。弾数制限がある以上ここに来るのは異常だが、
	// 落とすほどでもないので上限に張り付いたまま継続する
	return false;
}

void BulletManager::Update() {
	activeCount_ = 0;
	hitCountThisFrame_ = 0;

	for (Bullet& bullet : bullets_) {
		if (!bullet.alive) {
			continue;
		}

		++bullet.elapsedFrames;
		if (bullet.elapsedFrames >= bullet.lifeFrames) {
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

		bullet.previousPosition = bullet.position;
		bullet.position += bullet.direction * bullet.speed;

		// 移動させてから判定する。移動前に見ると、1フレーム前の位置で
		// 当たっていない状態を2度評価することになる
		if (ResolveHit(bullet)) {
			bullet.alive = false;
			++hitCountThisFrame_;
			continue;
		}

		++activeCount_;
	}
}

float BulletManager::DistanceSquaredToSegment(const Vector3& point,
	const Vector3& start, const Vector3& end) {

	Vector3 segment = end - start;
	float lengthSquared = Dot(segment, segment);
	if (lengthSquared <= kDirectionEpsilon) {
		Vector3 diff = point - start;
		return Dot(diff, diff);
	}

	// 線分上に射影して 0〜1 に丸める（線分の外へは出さない）
	float t = Dot(point - start, segment) / lengthSquared;
	t = std::clamp(t, 0.0f, 1.0f);

	Vector3 closest = start + segment * t;
	Vector3 diff = point - closest;
	return Dot(diff, diff);
}

bool BulletManager::ResolveHit(const Bullet& bullet) {
	for (IHittable* target : targets_) {
		if (!target || target == bullet.owner) {
			continue; // 自分の弾では当たらない
		}
		if (!target->IsHittable()) {
			continue; // 無敵中・撃破済み・同フレームのヒット上限
		}

		float combined = bullet.radius + target->GetHitRadius();
		float distanceSquared = DistanceSquaredToSegment(
			target->GetCenterPosition(), bullet.previousPosition, bullet.position);

		if (distanceSquared > combined * combined) {
			continue;
		}

		HitInfo hit;
		hit.damage = bullet.damage;
		hit.downValue = bullet.downValue;
		hit.reaction = bullet.reaction;
		hit.direction = bullet.direction;
		target->ApplyHit(hit);
		return true;
	}
	return false;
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
	ImGui::Text("Bullets : %d / %d   (hits this frame %d)", activeCount_, kMaxBullets, hitCountThisFrame_);
#endif
}
