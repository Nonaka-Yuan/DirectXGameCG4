#include "BossEnemy.h"
#include "Player.h"
#include "Stage.h"
#include "Sound/SoundPlayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>ステージの下端からこれだけ落ちたら消す（ボス部屋では起きない想定の保険）</summary>
	constexpr float kFallLimit = 10.0f;
	/// <summary>予兆の色。点滅させて、どの攻撃が来るか見分けられるようにする</summary>
	constexpr Vector4 kMeleeWindupColor = { 1.0f, 0.55f, 0.1f, 1.0f };
	constexpr Vector4 kShotWindupColor = { 1.0f, 0.9f, 0.2f, 1.0f };
	constexpr Vector4 kSlamWindupColor = { 0.9f, 0.1f, 0.1f, 1.0f };
	constexpr Vector4 kSwingColor = { 1.0f, 0.4f, 0.1f, 1.0f };
	constexpr Vector4 kMarkerColor = { 1.0f, 0.1f, 0.1f, 1.0f };
	/// <summary>
	/// 衝撃波の大きさ。当たり（shockwaveHalfWidth × shockwaveHalfHeight）の縦と横の平均を球の半径にする
	/// （エネルギー弾は丸いので、当たりの縦長に合わせきれない）
	/// </summary>
	constexpr float kShockwaveOrbRate = 0.5f;
	/// <summary>予兆の点滅の周期（フレーム）</summary>
	constexpr int kBlinkPeriod = 6;
	/// <summary>落下地点の印の厚み</summary>
	constexpr float kMarkerHalfHeight = 0.15f;
	/// <summary>地面を調べるときの、足元・前端からのずらし</summary>
	constexpr float kProbe = 0.1f;
}

BossEnemy::BossEnemy() {
	swingTransform_.Initialize();
	markerTransform_.Initialize();
	swingColor_.Initialize();
	swingColor_.SetColor(kSwingColor);
	markerColor_.Initialize();
	markerColor_.SetColor(kMarkerColor);
	// 衝撃波はプレイヤーの弾（青）と同じ作りの赤いエネルギー弾。敵の弾（オレンジ）より赤く
	shockwaveVisual_.Initialize({
		{ 1.0f, 0.85f, 0.8f, 1.0f },
		{ 1.0f, 0.15f, 0.08f, 0.9f },
		{ 1.0f, 0.03f, 0.03f, 0.4f },
		{ 1.0f, 0.12f, 0.08f, 0.5f },
	});
	for (Shockwave& wave : shockwaves_) {
		wave.orb.Initialize();
		wave.lifeTimer = 0;
	}
}

void BossEnemy::OnSpawn(const EnemyContext& context) {
	facing_ = (context.player.GetPosition().x < position_.x) ? -1.0f : 1.0f;
	shotsSinceSlam_ = 0;
	Enter(State::kIntro);
}

void BossEnemy::Enter(State state) {
	state_ = state;
	timer_ = 0;
	ResetBodyColor();
	PlayStateClip();
}

float BossEnemy::ClipSpeed(int clipFrames, int stateFrames) {
	return static_cast<float>(clipFrames) / static_cast<float>((std::max)(1, stateFrames));
}

void BossEnemy::PlayStateClip() {
	if (!HasModel()) {
		return;
	}
	const EnemyModelData& model = data_->model;
	switch (state_) {
	case State::kIntro:
		ShowWeapon(model.defaultWeapon);
		PlayClip("idle", true);
		break;
	case State::kWalk:
		// 地上か空中かで変わるので、毎フレーム Update で選ぶ
		ShowWeapon(model.defaultWeapon);
		break;
	case State::kMeleeWindup:
		// 溜めのあいだに、クリップの「振りかぶり」（当たりが出る前まで）を流す
		ShowWeapon(model.meleeWeapon);
		PlayClip("melee", false, ClipSpeed(data_->meleeClipStartup, ScaledFrames(data_->meleeWindupFrames)), true);
		break;
	case State::kMeleeActive:
		SetClipSpeed(ClipSpeed(data_->meleeClipActive, data_->meleeActiveFrames));
		break;
	case State::kShotWindup:
		// 溜めのあいだに、クリップの「弾が出るまで」を流す
		ShowWeapon(model.shotWeapon);
		PlayClip("shot", false, ClipSpeed(data_->shotClipFire, ScaledFrames(data_->shotWindupFrames)), true);
		break;
	case State::kSlamWindup:
		// 溜めのあいだに大剣を頭上へ振りかぶる（クリップの 0〜slamClipHold）
		ShowWeapon(model.meleeWeapon);
		PlayClip("slam", false, ClipSpeed(data_->slamClipHold, ScaledFrames(data_->slamWindupFrames)), true);
		break;
	case State::kSlamRise:
	case State::kSlamTrack:
	case State::kSlamHang:
	case State::kSlamFall:
		// 跳んでから着地まで、振りかぶった姿勢で止める
		SetClipSpeed(0.0f);
		break;
	case State::kRecover:
		// 近接・撃つのあとは、同じクリップの残りを隙の長さで流しきる
		switch (recoverKind_) {
		case RecoverKind::kMelee:
			SetClipSpeed(ClipSpeed(data_->meleeClipTotal - data_->meleeClipStartup - data_->meleeClipActive, ScaledFrames(recoverFrames_)));
			break;
		case RecoverKind::kShot:
			SetClipSpeed(ClipSpeed(data_->shotClipTotal - data_->shotClipFire, ScaledFrames(recoverFrames_)));
			break;
		case RecoverKind::kSlam:
			// 着地と同時に叩きつけ、残り（立ち直りまで）を隙の長さで流しきる
			SetClipSpeed(ClipSpeed(data_->slamClipTotal - data_->slamClipHold, ScaledFrames(recoverFrames_)));
			break;
		}
		break;
	}
}

bool BossEnemy::IsAngry() const {
	return GetHp() * 2 <= data_->hp;
}

int BossEnemy::ScaledFrames(int frames) const {
	if (!IsAngry()) {
		return frames;
	}
	return (std::max)(1, static_cast<int>(static_cast<float>(frames) * data_->angryTimeScale));
}

void BossEnemy::MeleeBox(Vector2& center, Vector2& halfSize) const {
	const float reachHalf = data_->meleeReach * 0.5f;
	halfSize = { reachHalf, (data_->meleeTop - data_->meleeBottom) * 0.5f };
	center = {
		position_.x + facing_ * (data_->halfSize.x + reachHalf),
		position_.y + (data_->meleeBottom + data_->meleeTop) * 0.5f,
	};
}

void BossEnemy::CollectAttackBoxes(std::vector<EnemyAttackBox>& out) const {
	if (state_ == State::kMeleeActive) {
		EnemyAttackBox box;
		MeleeBox(box.center, box.halfSize);
		box.damage = data_->meleeDamage;
		out.push_back(box);
	}
	for (const Shockwave& wave : shockwaves_) {
		if (wave.IsActive()) {
			out.push_back({ wave.position, { data_->shockwaveHalfWidth, data_->shockwaveHalfHeight }, data_->shockwaveDamage });
		}
	}
}

void BossEnemy::ChooseRangedAttack(const EnemyContext& context) {
	// 撃つのと叩きつけを交互に。乗り物のままでいるプレイヤーには叩きつけ（衝撃波はジャンプでしか避けられない）
	const bool punishVehicle = data_->slamWhenPlayerVehicle && context.player.IsVehicle();
	if (punishVehicle || shotsSinceSlam_ + 1 >= data_->slamEvery) {
		shotsSinceSlam_ = 0;
		Enter(State::kSlamWindup);
	} else {
		++shotsSinceSlam_;
		Enter(State::kShotWindup);
	}
}

void BossEnemy::Fire(EnemyContext& context) {
	// 銃口（モデルの銃を持つ手）から。モデルが無ければ顔のあたり（体の上の方）から。プレイヤーの体の中心へ撃つ
	Vector2 from = { position_.x + facing_ * data_->halfSize.x, position_.y + data_->halfSize.y * 1.4f };
	TryGetMuzzle(from);
	const Vector2 to = context.player.GetCenter();
	const float baseAngle = std::atan2(to.y - from.y, to.x - from.x);

	const int count = IsAngry() ? data_->angryShotCount : data_->shotCount;
	const float spread = data_->angrySpreadDegrees * std::numbers::pi_v<float> / 180.0f;
	for (int i = 0; i < count; ++i) {
		// 真ん中がプレイヤーを向き、残りは左右に spread ずつ開く
		const float offset = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * spread;
		const float angle = baseAngle + (count > 1 ? offset : 0.0f);
		context.shots.push_back({ from, { std::cos(angle) * data_->bulletSpeed, std::sin(angle) * data_->bulletSpeed }, data_->bulletDamage });
	}
}

void BossEnemy::SpawnShockwaves() {
	const float directions[] = { -1.0f, 1.0f };
	for (size_t i = 0; i < shockwaves_.size(); ++i) {
		Shockwave& wave = shockwaves_[i];
		wave.direction = directions[i];
		wave.groundY = position_.y;
		wave.position = {
			position_.x + wave.direction * (data_->halfSize.x + data_->shockwaveHalfWidth),
			position_.y + data_->shockwaveHalfHeight,
		};
		wave.lifeTimer = data_->shockwaveLifeFrames;
		wave.orb.Reset({ wave.position.x, wave.position.y, 0.0f });
	}
}

void BossEnemy::UpdateShockwaves(const Stage& stage) {
	for (Shockwave& wave : shockwaves_) {
		if (!wave.IsActive()) {
			continue;
		}
		wave.position.x += wave.direction * data_->shockwaveSpeed;
		--wave.lifeTimer;

		// 前が壁、または足元の床が途切れたら消える（地面を這うので、宙には出ない）
		const float frontX = wave.position.x + wave.direction * data_->shockwaveHalfWidth;
		const bool hitsWall = stage.IsSolid(Stage::ToTile(frontX), Stage::ToTile(wave.groundY + kProbe));
		const bool lostFloor = !stage.IsSolid(Stage::ToTile(wave.position.x), Stage::ToTile(wave.groundY - kProbe));
		if (hitsWall || lostFloor) {
			wave.lifeTimer = 0;
			continue;
		}

		const float radius = (data_->shockwaveHalfWidth + data_->shockwaveHalfHeight) * kShockwaveOrbRate;
		wave.orb.Update({ wave.position.x, wave.position.y, 0.0f }, radius, shockwaveVisual_.look);
	}
}

bool BossEnemy::FindGroundBelow(const Stage& stage, float& groundY) const {
	const int x = Stage::ToTile(position_.x);
	for (int y = Stage::ToTile(position_.y); y >= 0; --y) {
		if (stage.IsSolid(x, y)) {
			groundY = (y + 1) * Stage::kTileSize;
			return true;
		}
	}
	return false;
}

void BossEnemy::Update(EnemyContext& context) {
	++timer_;
	const Vector2& player = context.player.GetPosition();
	const float dx = player.x - position_.x;
	const bool blink = (timer_ / kBlinkPeriod) % 2 == 0;

	velocity_.x = 0.0f;
	// 叩きつけで宙にいるあいだは重力を使わず、速さを直接決める
	bool usesGravity = true;
	hasSlamMarker_ = false;

	switch (state_) {
	case State::kIntro:
		if (timer_ >= data_->introFrames) {
			Enter(State::kWalk);
		}
		break;

	case State::kWalk: {
		facing_ = (dx < 0.0f) ? -1.0f : 1.0f;
		// 怒っているときは歩きも速く（時間の倍率の逆数）
		const float speedScale = IsAngry() ? 1.0f / data_->angryTimeScale : 1.0f;
		velocity_.x = facing_ * data_->walkSpeed * speedScale;
		// 地上は歩くクリップ（歩く速さに合わせる）、跳んでいるあいだは落ちるクリップ
		if (isGrounded_) {
			PlayClip("run", true, data_->runAnimSpeed * speedScale);
		} else {
			PlayClip("fall", true);
		}

		// 段差に当たった・プレイヤーが上の足場にいるならジャンプして追う
		const bool playerAbove = player.y > position_.y + data_->jumpTriggerHeight && std::fabs(dx) < data_->jumpTriggerRange;
		if (isGrounded_ && (wasBlocked_ || playerAbove)) {
			velocity_.y = data_->jumpSpeed;
		}

		// 近接の間合い（横が近く、高さもだいたい同じ）に入ったら振る。入らないまま歩き続けたら撃つか叩きつける
		const bool inMeleeRange = std::fabs(dx) <= data_->meleeRange
			&& player.y < position_.y + data_->meleeTop && player.y > position_.y - 1.0f;
		if (isGrounded_ && inMeleeRange) {
			Enter(State::kMeleeWindup);
		} else if (isGrounded_ && timer_ >= ScaledFrames(data_->walkFrames)) {
			ChooseRangedAttack(context);
		}
		break;
	}

	case State::kMeleeWindup:
		SetBodyColor(blink ? kMeleeWindupColor : data_->color);
		if (timer_ >= ScaledFrames(data_->meleeWindupFrames)) {
			Enter(State::kMeleeActive);
			SoundPlayer::GetInstance()->Play("se_boss_melee");
		}
		break;

	case State::kMeleeActive:
		// 振りながら少し踏み込む
		velocity_.x = facing_ * data_->meleeLungeSpeed;
		SetBodyColor(kMeleeWindupColor);
		if (timer_ >= data_->meleeActiveFrames) {
			recoverFrames_ = data_->meleeRecoverFrames;
			recoverKind_ = RecoverKind::kMelee;
			Enter(State::kRecover);
		}
		break;

	case State::kShotWindup:
		// 溜めのあいだもプレイヤーの方を向き続ける（撃つ瞬間の位置を狙う）
		facing_ = (dx < 0.0f) ? -1.0f : 1.0f;
		SetBodyColor(blink ? kShotWindupColor : data_->color);
		if (timer_ >= ScaledFrames(data_->shotWindupFrames)) {
			Fire(context);
			recoverFrames_ = data_->shotRecoverFrames;
			recoverKind_ = RecoverKind::kShot;
			Enter(State::kRecover);
		}
		break;

	case State::kSlamWindup:
		SetBodyColor(blink ? kSlamWindupColor : data_->color);
		if (timer_ >= ScaledFrames(data_->slamWindupFrames)) {
			slamLaunchY_ = position_.y;
			Enter(State::kSlamRise);
			SoundPlayer::GetInstance()->Play("se_boss_jump");
		}
		break;

	case State::kSlamRise:
		usesGravity = false;
		velocity_.y = data_->slamRiseSpeed;
		SetBodyColor(kSlamWindupColor);
		if (position_.y >= slamLaunchY_ + data_->slamHeight) {
			Enter(State::kSlamTrack);
		}
		break;

	case State::kSlamTrack: {
		// プレイヤーの真上へ寄っていく。地面に落下地点の印を出す
		usesGravity = false;
		velocity_.y = 0.0f;
		velocity_.x = std::clamp(dx, -data_->slamTrackSpeed, data_->slamTrackSpeed);
		hasSlamMarker_ = FindGroundBelow(context.stage, slamMarkerY_);
		SetBodyColor(kSlamWindupColor);
		if (timer_ >= data_->slamTrackFrames) {
			Enter(State::kSlamHang);
		}
		break;
	}

	case State::kSlamHang:
		// 止まって、落ちる直前の猶予。印は点滅させる
		usesGravity = false;
		velocity_.y = 0.0f;
		hasSlamMarker_ = blink && FindGroundBelow(context.stage, slamMarkerY_);
		SetBodyColor(kSlamWindupColor);
		if (timer_ >= ScaledFrames(data_->slamHangFrames)) {
			Enter(State::kSlamFall);
		}
		break;

	case State::kSlamFall:
		usesGravity = false;
		velocity_.y = -data_->slamFallSpeed;
		hasSlamMarker_ = FindGroundBelow(context.stage, slamMarkerY_);
		SetBodyColor(kSlamWindupColor);
		break;

	case State::kRecover:
		if (timer_ >= ScaledFrames(recoverFrames_)) {
			Enter(State::kWalk);
		}
		break;
	}

	// --- 重力とブロック ---
	if (usesGravity) {
		velocity_.y -= data_->gravity;
		if (velocity_.y < -data_->maxFallSpeed) {
			velocity_.y = -data_->maxFallSpeed;
		}
	}
	const Vector2& half = data_->halfSize;
	Vector2 center = GetCenter();
	const Stage::CollisionResult hit = context.stage.MoveAndCollide(center, half, velocity_);
	position_ = { center.x, center.y - half.y };
	isGrounded_ = hit.hitFloor;
	wasBlocked_ = hit.hitLeft || hit.hitRight;

	// 跳び上がりで天井に当たったら、そこから寄り始める
	if (state_ == State::kSlamRise && hit.hitCeiling) {
		Enter(State::kSlamTrack);
	}
	// 叩きつけの着地。左右に衝撃波を出して、長めの隙
	if (state_ == State::kSlamFall && hit.hitFloor) {
		SpawnShockwaves();
		SoundPlayer::GetInstance()->Play("se_boss_slam");
		recoverFrames_ = data_->slamRecoverFrames;
		recoverKind_ = RecoverKind::kSlam;
		Enter(State::kRecover);
	}

	UpdateShockwaves(context.stage);
	SetModelFacing(facing_);

	if (position_.y < -kFallLimit) {
		Finish();
	}
}

void BossEnemy::DrawExtra(Model& model, const Camera& camera) {
	// 近接攻撃の振りの当たりを、横に平たい楕円で見せる（溜めのあいだは出さない。予兆は体の色で出している）
	/*if (state_ == State::kMeleeActive) {
		Vector2 center;
		Vector2 halfSize;
		MeleeBox(center, halfSize);
		swingTransform_.scale_ = { halfSize.x, halfSize.y, 0.5f };
		swingTransform_.translation_ = { center.x, center.y, 0.0f };
		swingTransform_.UpdateMatrix();
		swingTransform_.TransferMatrix();
		model.Draw(swingTransform_, camera, &swingColor_);
	}*/

	// 叩きつけの落下地点。体の幅の、薄く平たい楕円を地面に置く
	if (hasSlamMarker_) {
		markerTransform_.scale_ = { data_->halfSize.x, kMarkerHalfHeight, 1.2f };
		markerTransform_.translation_ = { position_.x, slamMarkerY_ + kMarkerHalfHeight, 0.0f };
		markerTransform_.UpdateMatrix();
		markerTransform_.TransferMatrix();
		model.Draw(markerTransform_, camera, &markerColor_);
	}

}

void BossEnemy::DrawEffects(const Camera& camera) {
	for (Shockwave& wave : shockwaves_) {
		if (wave.IsActive()) {
			wave.orb.Draw(shockwaveVisual_.look, camera);
		}
	}
}
