#include "BulletManager.h"
#include "Game/Sound/SoundPlayer.h"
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

	// ビームは高さ1・半径1で作っておいて、軸ごとのスケールで伸ばす。
	// 技ごとに長さと太さが違ってもメッシュを作り直さずに済む
	uint32_t defaultTexture = TextureManager::GetInstance()->Load(kDefaultBeamTexture);
	Primitive::CylinderDesc desc;
	desc.radiusTop = 1.0f;
	desc.radiusBottom = 1.0f;
	desc.height = 1.0f;
	desc.segments = kBeamSegments;

	for (auto& beam : beams_) {
		beam = Primitive::CreateCylinder(desc, defaultTexture);
		beam->SetBlendMode(BlendMode::kAdd);
	}
	for (auto& halo : halos_) {
		halo = Primitive::CreateCylinder(desc, defaultTexture);
		halo->SetBlendMode(BlendMode::kAdd);
	}

	Clear();
}

void BulletManager::UpdateBeamVisual(size_t index) {
	const Bullet& bullet = bullets_[index];
	Primitive& beam = *beams_[index];

	// シリンダーはY軸が中心軸。+Y を進行方向へ倒す角度を出す。
	// この engine の回転は Rx→Ry の順に効くので、
	//   Rx で +Y を進行方向の傾きまで倒し、Ry で水平の向きへ回す
	// という2段で決まる（Rzは要らない）
	const Vector3& direction = bullet.direction;
	float pitch = std::acos(std::clamp(direction.y, -1.0f, 1.0f));
	float yaw = std::atan2(direction.x, direction.z);
	beam.SetRotation({ pitch, yaw, 0.0f });

	// 撃った位置から進んだぶんで長さを頭打ちにする。
	// **長いビームほど効きます。** 撃った瞬間から全長で描くと、
	// 尾が機体を突き抜けて後ろへ飛び出すので、銃口から生えてくるように見えません
	float travelled = Length(bullet.position - bullet.spawnPosition);
	float visibleLength = (std::min)(bullet.beam.length, travelled);
	if (visibleLength <= 0.0f) {
		return;
	}

	// 弾の座標は当たり判定の点なので、そこがビームの**先端**に来るように半分ぶん下げる。
	// 中心を合わせると、判定より前へ絵が飛び出して当たっていないのに刺さって見える
	beam.SetPosition(bullet.position - direction * (visibleLength * 0.5f));
	beam.SetScale(Vector3{ bullet.beam.radius, visibleLength, bullet.beam.radius });

	beam.SetColor({ bullet.beam.color.x, bullet.beam.color.y, bullet.beam.color.z, 1.0f });
	beam.SetTextureHandle(bullet.beamTextureHandle);
	// Vが軸方向なので、ここを動かすとエネルギーが軸に沿って流れる
	beam.SetUVScrollSpeed({ 0.0f, bullet.beam.scrollSpeed });
	beam.Update();

	// --- ハロー ---
	// 芯とまったく同じ位置・向き・長さで、太さと明るさだけ変える。
	// ずらすと2本に見えてしまうので、変えるのは半径と色だけにすること
	const BeamHaloSpec& halo = bullet.beam.halo;
	if (halo.radiusScale <= 0.0f) {
		return;
	}

	Primitive& glow = *halos_[index];
	glow.SetRotation({ pitch, yaw, 0.0f });
	glow.SetPosition(beam.GetPosition());
	glow.SetScale(Vector3{
		bullet.beam.radius * halo.radiusScale,
		visibleLength,
		bullet.beam.radius * halo.radiusScale });

	// 色が書いてあればそれを使う。無ければ芯の色を暗くしたもの。
	// **芯を白く、ハローに色を持たせる**のがビームらしく見える組み合わせです
	Vector3 haloColor = (halo.color.x >= 0.0f)
		? halo.color
		: bullet.beam.color * halo.brightness;
	glow.SetColor({ haloColor.x, haloColor.y, haloColor.z, 1.0f });
	glow.SetTextureHandle(bullet.haloTextureHandle);
	// 芯より少しゆっくり流すと、2枚が同じ模様で重なって見えない
	glow.SetUVScrollSpeed({ 0.0f, bullet.beam.scrollSpeed * 0.6f });
	glow.Update();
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

void BulletManager::ClearHomingTarget(const ITargetProvider* gone) {
	if (!gone) {
		return;
	}

	for (Bullet& bullet : bullets_) {
		if (!bullet.alive) {
			continue;
		}

		// 誘導先。切っても弾は消さない。そのまま直進する
		if (bullet.target == gone) {
			bullet.target = nullptr;
			bullet.homing = 0.0f;
		}
	}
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
		bullet.spawnPosition = request.position;
		bullet.direction = request.direction * (1.0f / length);
		bullet.speed = request.spec.speed;
		bullet.radius = request.spec.radius;
		bullet.lifeFrames = request.spec.lifeFrames;
		bullet.elapsedFrames = 0;
		bullet.homing = request.spec.homing;

		// 見た目。テクスチャは番号にして持つ（毎フレーム文字列で引き直さないため）。
		// TextureManager がパスでキャッシュしているので、2発目以降は読み直しません
		bullet.beam = request.spec.beam;
		if (bullet.beam.length > 0.0f) {
			const std::string& path = bullet.beam.texture.empty() ? kDefaultBeamTexture : bullet.beam.texture;
			bullet.beamTextureHandle = TextureManager::GetInstance()->Load(path);

			// ハローは指定が無ければ芯と同じ絵。暗くするだけでも縁のぼかしにはなる
			bullet.haloTextureHandle = bullet.beam.halo.texture.empty()
				? bullet.beamTextureHandle
				: TextureManager::GetInstance()->Load(bullet.beam.halo.texture);
		}

		bullet.target = request.target;
		bullet.owner = request.owner;
		bullet.damage = request.damage;
		bullet.downValue = request.downValue;
		bullet.reaction = request.reaction;

		// 銃口フラッシュ。撃った瞬間にしか無い情報（銃口の位置と向き）はここにしかない
		if (spark_) {
			SparkEffect::Spec muzzle = spark_->GetMuzzleSpec();
			// ビームの色を持っている技なら、その色で光らせる。
			// 銃口だけ別の色だと、同じ武装から出たものに見えない
			if (bullet.beam.length > 0.0f) {
				muzzle.color = bullet.beam.color;
			}
			// 火花は当たった向きの逆へ跳ねるので、銃口では進行方向を反転して渡す
			spark_->Spawn(bullet.position, bullet.direction * -1.0f, muzzle);
		}

		// 発射音。**銃口フラッシュと同じ場所**（全部の射撃がここへ合流します）。
		// id は弾が持っているので、武装や機体を増やしてもここは変わりません
		SoundPlayer::GetInstance()->PlayAt(request.spec.sound, bullet.position);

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

	for (size_t i = 0; i < bullets_.size(); ++i) {
		Bullet& bullet = bullets_[i];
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

		// フィールドの外へ出た弾は消す。機体は制限の内側で止まるので、
		// これが無いと「絶対に誰にも当たらない弾」が寿命ぶん飛び続けます
		if (fieldBounds_ && IsOutsideField(bullet.position, *fieldBounds_)) {
			bullet.alive = false;
			continue;
		}

		// 見た目を今の位置と向きに合わせる。生き残った弾だけでよい
		if (bullet.beam.length > 0.0f) {
			UpdateBeamVisual(i);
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
		// 自分の弾と味方は素通し。格闘と同じ関数を通しているので、
		// 陣営のルールを足しても両方に効きます
		if (!IsHostile(bullet.owner, target)) {
			continue;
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
		// 火花を散らす場所。弾が消えた位置をそのまま使う
		hit.position = bullet.position;
		target->ApplyHit(hit);
		return true;
	}
	return false;
}

void BulletManager::Draw(const Camera& camera) {
	if (!model_) {
		return;
	}

	// ビームを持つ弾は後でまとめて描く。加算合成のものを不透明の後ろに回すため
	for (size_t i = 0; i < bullets_.size(); ++i) {
		const Bullet& bullet = bullets_[i];
		if (!bullet.alive || bullet.beam.length > 0.0f) {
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

void BulletManager::DrawBeams(const Camera& camera) {
	// ハローを先に、芯を後に。加算合成なので結果は同じだが、
	// 「外側の光の中に芯がある」という重ね順を崩さないため
	for (size_t i = 0; i < bullets_.size(); ++i) {
		if (!bullets_[i].alive || bullets_[i].beam.length <= 0.0f) {
			continue;
		}
		if (bullets_[i].beam.halo.radiusScale > 0.0f) {
			halos_[i]->Draw(camera);
		}
	}

	for (size_t i = 0; i < bullets_.size(); ++i) {
		if (!bullets_[i].alive || bullets_[i].beam.length <= 0.0f) {
			continue;
		}
		beams_[i]->Draw(camera);
	}
}

void BulletManager::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("Bullets : %d / %d   (hits this frame %d)", activeCount_, kMaxBullets, hitCountThisFrame_);
#endif
}
