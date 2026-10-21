#include "Player.h"
#include "Stage.h"
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>現在の値を、目標へ step だけ近づける（行き過ぎない）</summary>
	float MoveToward(float current, float target, float step) {
		if (std::fabs(target - current) <= step) {
			return target;
		}
		return current + (target > current ? step : -step);
	}
}

void Player::Initialize() {
	transform_.Initialize();
	model_ = Model::CreateSphere();
	Respawn({ 0.0f, 0.0f });

	bulletModel_ = Model::CreateSphere();
	bulletModel_->SetColor({ 0.2f, 0.5f, 1.0f, 1.0f });
	for (PlayerBullet& bullet : bullets_) {
		bullet.Initialize();
	}
}

void Player::Respawn(const Vector2& position) {
	position_ = position;
	velocityX_ = 0.0f;
	velocityY_ = 0.0f;
	isGrounded_ = false;
	mode_ = kHumanoid;
	facing_ = 1.0f;
	rushTimer_ = 0;
	rushCooldownTimer_ = 0;
	isInvincible_ = false;
	hp_ = maxHp_;
	damageInvincibleTimer_ = 0;
	knockbackTimer_ = 0;
	bounceGraceTimer_ = 0;
	isDefeated_ = false;
	for (PlayerBullet& bullet : bullets_) {
		bullet.Deactivate();
	}
	UpdateTransform();
}

void Player::BounceFromRush(float sourceX) {
	if (rushTimer_ == 0) {
		return;
	}
	// 突進をここで終える（クールタイムは突進を始めたときに入れた分がそのまま続く）
	rushTimer_ = 0;
	isInvincible_ = false;
	knockbackTimer_ = rushBounceFrames_;
	bounceGraceTimer_ = rushBounceGraceFrames_;
	const float away = (position_.x < sourceX) ? -1.0f : 1.0f;
	velocityX_ = away * rushBounceSpeedX_;
	velocityY_ = rushBounceSpeedY_;
}

bool Player::TakeDamage(int damage, float sourceX) {
	if (IsInvincible() || isDefeated_) {
		return false;
	}
	hp_ -= damage;
	if (hp_ <= 0) {
		hp_ = 0;
		isDefeated_ = true;
		return true;
	}
	damageInvincibleTimer_ = damageInvincibleFrames_;
	knockbackTimer_ = knockbackFrames_;
	// 当てたものと反対側へ、少し浮かせて弾く（向きは変えない）
	const float away = (position_.x < sourceX) ? -1.0f : 1.0f;
	velocityX_ = away * knockbackSpeedX_;
	velocityY_ = knockbackSpeedY_;
	return true;
}

float Player::ReadMoveInput() const {
	Input* input = Input::GetInstance();

	float keyboard = 0.0f;
	if (input->PushKey(DIK_A) || input->PushKey(DIK_LEFT)) {
		keyboard -= 1.0f;
	}
	if (input->PushKey(DIK_D) || input->PushKey(DIK_RIGHT)) {
		keyboard += 1.0f;
	}

	// パッドの左スティック。遊びの内側は 0、外側は 0〜1 に引き伸ばす（遊びの境目で急に動き出さないように）
	float stick = 0.0f;
	XINPUT_STATE pad = {};
	if (input->GetJoystickState(0, pad)) {
		const float raw = static_cast<float>(pad.Gamepad.sThumbLX) / 32768.0f;
		const float magnitude = std::fabs(raw);
		if (magnitude > stickDeadZone_) {
			const float scaled = (magnitude - stickDeadZone_) / (1.0f - stickDeadZone_);
			stick = (raw < 0.0f ? -scaled : scaled);
		}
	}

	// 両方使われたら傾きが大きいほうを採る（足し算すると 1 を超える）
	return std::fabs(stick) > std::fabs(keyboard) ? stick : keyboard;
}

bool Player::IsJumpTriggered() const {
	Input* input = Input::GetInstance();
	if (input->TriggerKey(DIK_W)) {
		return true;
	}
	XINPUT_STATE pad = {};
	XINPUT_STATE previous = {};
	if (input->GetJoystickState(0, pad) && input->GetJoystickStatePrevious(0, previous)) {
		return (pad.Gamepad.wButtons & XINPUT_GAMEPAD_A) != 0 && (previous.Gamepad.wButtons & XINPUT_GAMEPAD_A) == 0;
	}
	return false;
}

bool Player::IsJumpHeld() const {
	Input* input = Input::GetInstance();
	if (input->PushKey(DIK_W)) {
		return true;
	}
	XINPUT_STATE pad = {};
	return input->GetJoystickState(0, pad) && (pad.Gamepad.wButtons & XINPUT_GAMEPAD_A) != 0;
}

bool Player::IsTransformTriggered() const {
	Input* input = Input::GetInstance();
	if (input->TriggerKey(DIK_SPACE)) {
		return true;
	}
	XINPUT_STATE pad = {};
	XINPUT_STATE previous = {};
	if (input->GetJoystickState(0, pad) && input->GetJoystickStatePrevious(0, previous)) {
		return (pad.Gamepad.wButtons & XINPUT_GAMEPAD_X) != 0 && (previous.Gamepad.wButtons & XINPUT_GAMEPAD_X) == 0;
	}
	return false;
}

bool Player::IsShootTriggered() const {
	Input* input = Input::GetInstance();
	if (input->TriggerKey(DIK_J)) {
		return true;
	}
	XINPUT_STATE pad = {};
	XINPUT_STATE previous = {};
	if (input->GetJoystickState(0, pad) && input->GetJoystickStatePrevious(0, previous)) {
		return (pad.Gamepad.wButtons & XINPUT_GAMEPAD_B) != 0 && (previous.Gamepad.wButtons & XINPUT_GAMEPAD_B) == 0;
	}
	return false;
}

void Player::Shoot() {
	for (PlayerBullet& bullet : bullets_) {
		if (bullet.IsActive()) {
			continue;
		}
		// 体の中心から、向いている側へ出す
		const Vector2 center = GetCenter();
		const Vector3 muzzle = {
			center.x + facing_ * muzzleOffsetX_,
			center.y + muzzleOffsetY_,
			0.0f,
		};
		bullet.Fire(muzzle, facing_ * bulletSpeed_, bulletLifeFrames_, bulletScale_);
		return;
	}
}

void Player::StartRush() {
	rushTimer_ = rushFrames_;
	rushCooldownTimer_ = rushFrames_ + rushCooldownFrames_;
	velocityX_ = facing_ * rushSpeed_;
	isInvincible_ = true;
}

void Player::TryTransform(const Stage& stage) {
	const Mode next = (mode_ == Mode::kHumanoid) ? Mode::kVehicle : Mode::kHumanoid;
	// 足元を揃えたまま大きさを変えるので、中心は変わったあとの高さで求める
	const Vector2& nextHalf = GetHalfSize(next);
	const Vector2 nextCenter = { position_.x, position_.y + nextHalf.y };
	if (stage.Overlaps(nextCenter, nextHalf)) {
		return;
	}
	mode_ = next;
}

void Player::UpdateTransform() {
	// 見た目は当たりの四角に合わせた楕円（球の半径を1として、スケール＝半分の大きさ）。リソース作成前の仮
	const Vector2& half = GetHalfSize();
	const Vector2 center = GetCenter();
	transform_.scale_ = { half.x, half.y, 1.0f };
	transform_.translation_ = { center.x, center.y, 0.0f };
	transform_.UpdateMatrix();
	transform_.TransferMatrix();
}

void Player::Update(const Stage& stage) {
	// やられたら、シーンがやり直すまで止まる
	if (isDefeated_) {
		return;
	}

	const bool isRushing = rushTimer_ > 0;
	if (rushCooldownTimer_ > 0) {
		--rushCooldownTimer_;
	}
	if (damageInvincibleTimer_ > 0) {
		--damageInvincibleTimer_;
	}
	if (bounceGraceTimer_ > 0) {
		--bounceGraceTimer_;
	}
	// 弾かれているあいだは操作できない
	const bool isKnockedBack = knockbackTimer_ > 0;
	if (isKnockedBack) {
		--knockbackTimer_;
	}

	if (isKnockedBack) {
		// 弾かれた勢いのまま流れる（velocityX_ は TakeDamage で入れたまま）
	} else if (isRushing) {
		// 突進中は入力を受け付けず、向いている方向へ一定の速さで進む
		velocityX_ = facing_ * rushSpeed_;
		--rushTimer_;
		if (rushTimer_ == 0) {
			// 突進が終わったら無敵を解き、速度は通常の最高速度までに戻す
			isInvincible_ = false;
			const float vehicleMax = maxSpeed_ * vehicleSpeedScale_;
			velocityX_ = facing_ * vehicleMax;
		}
	} else {
		const float input = ReadMoveInput();
		if (input != 0.0f) {
			facing_ = (input < 0.0f) ? -1.0f : 1.0f;
		}

		const float speedScale = (mode_ == Mode::kVehicle) ? vehicleSpeedScale_ : 1.0f;
		const float targetSpeed = input * maxSpeed_ * speedScale;

		// 入力があれば加速、無ければ減速。向きを急に逆にしたときは、まず減速してから逆へ進む
		const float step = (targetSpeed == 0.0f) ? deceleration_ : acceleration_;
		velocityX_ = MoveToward(velocityX_, targetSpeed, step);
	}

	// --- 変形 ---
	// 突進中は変形できない（突進を途中で切り上げて無敵だけ使う、を防ぐ）
	if (!isKnockedBack && rushTimer_ == 0 && IsTransformTriggered()) {
		TryTransform(stage);
	}

	// --- 突進（乗り物形態で射撃ボタン） ---
	if (!isKnockedBack && mode_ == Mode::kVehicle && rushTimer_ == 0 && rushCooldownTimer_ == 0 && IsShootTriggered()) {
		StartRush();
	}

	// --- ジャンプ（人型のみ） ---
	if (!isKnockedBack && mode_ == Mode::kHumanoid && isGrounded_ && IsJumpTriggered()) {
		velocityY_ = jumpSpeed_;
	}

	// 立っていても重力はかけ続ける。床で止められたら着地、止められなければ足場から落ちる
	// 上昇中にボタンを離したら重力を強めて、上昇を早く切り上げる（押している長さで高さが変わる）
	const bool isCutting = velocityY_ > 0.0f && (mode_ == Mode::kVehicle || !IsJumpHeld());
	velocityY_ -= gravity_ * (isCutting ? jumpCutGravityScale_ : 1.0f);
	if (velocityY_ < -maxFallSpeed_) {
		velocityY_ = -maxFallSpeed_;
	}

	// --- ブロックとの当たり ---
	const Vector2& half = GetHalfSize();
	Vector2 center = GetCenter();
	Vector2 velocity = { velocityX_, velocityY_ };
	const Stage::CollisionResult hit = stage.MoveAndCollide(center, half, velocity);
	position_ = { center.x, center.y - half.y };
	velocityX_ = velocity.x;
	velocityY_ = velocity.y;
	isGrounded_ = hit.hitFloor;

	// 穴に落ちたらやられ
	if (position_.y < -fallLimit_) {
		isDefeated_ = true;
		return;
	}

	// --- 射撃（人型で射撃ボタン。押すたびに1発） ---
	if (!isKnockedBack && mode_ == Mode::kHumanoid && IsShootTriggered()) {
		Shoot();
	}
	for (PlayerBullet& bullet : bullets_) {
		bullet.Update();
		// ブロックに当たったら消える
		if (bullet.IsActive() && stage.IsSolidAt(bullet.GetPosition())) {
			bullet.Deactivate();
		}
	}

	UpdateTransform();
}

void Player::Draw(const Camera& camera) {
	Model::PreDraw();
	// やられた直後の無敵のあいだは点滅する（4フレームごとに消す）
	const bool isBlinkHidden = damageInvincibleTimer_ > 0 && (damageInvincibleTimer_ / 4) % 2 == 0;
	if (!isBlinkHidden) {
		model_->Draw(transform_, camera);
	}
	for (PlayerBullet& bullet : bullets_) {
		bullet.Draw(*bulletModel_, camera);
	}
	Model::PostDraw();
}

void Player::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Player");
	ImGui::Text("x = %.2f  vx = %.3f", position_.x, velocityX_);
	ImGui::Text("mode = %s", mode_ == kHumanoid ? "Humanoid" : "Vehicle");
	ImGui::Text("y = %.2f  vy = %.3f  grounded = %d", position_.y, velocityY_, isGrounded_ ? 1 : 0);
	ImGui::Text("rush = %d  cooldown = %d  invincible = %d", rushTimer_, rushCooldownTimer_, isInvincible_ ? 1 : 0);
	ImGui::Text("hp = %d / %d  damage invincible = %d  knockback = %d", hp_, maxHp_, damageInvincibleTimer_, knockbackTimer_);
	ImGui::DragInt("Max HP", &maxHp_, 1, 1, 99);
	ImGui::DragInt("Damage invincible frames", &damageInvincibleFrames_, 1, 0, 300);
	ImGui::DragInt("Knockback frames", &knockbackFrames_, 1, 0, 120);
	ImGui::DragFloat("Knockback speed X", &knockbackSpeedX_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Knockback speed Y", &knockbackSpeedY_, 0.005f, 0.0f, 1.0f);
	ImGui::DragInt("Rush bounce frames", &rushBounceFrames_, 1, 0, 120);
	ImGui::DragFloat("Rush bounce speed X", &rushBounceSpeedX_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Rush bounce speed Y", &rushBounceSpeedY_, 0.005f, 0.0f, 1.0f);
	ImGui::DragInt("Rush bounce grace", &rushBounceGraceFrames_, 1, 0, 120);
	ImGui::DragFloat("Bullet speed", &bulletSpeed_, 0.01f, 0.0f, 2.0f);
	ImGui::DragInt("Bullet life", &bulletLifeFrames_, 1, 1, 300);
	ImGui::DragFloat("Bullet scale", &bulletScale_, 0.01f, 0.05f, 2.0f);
	ImGui::DragFloat("Muzzle offset X", &muzzleOffsetX_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Muzzle offset Y", &muzzleOffsetY_, 0.01f, -1.0f, 2.0f);
	ImGui::DragFloat("Vehicle speed scale", &vehicleSpeedScale_, 0.01f, 1.0f, 4.0f);
	ImGui::DragFloat("Rush speed", &rushSpeed_, 0.01f, 0.0f, 2.0f);
	ImGui::DragInt("Rush frames", &rushFrames_, 1, 1, 120);
	ImGui::DragInt("Rush cooldown", &rushCooldownFrames_, 1, 0, 300);
	ImGui::DragFloat("Max speed", &maxSpeed_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Acceleration", &acceleration_, 0.001f, 0.001f, 1.0f);
	ImGui::DragFloat("Deceleration", &deceleration_, 0.001f, 0.001f, 1.0f);
	ImGui::DragFloat("Jump speed", &jumpSpeed_, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat("Gravity", &gravity_, 0.001f, 0.001f, 0.2f);
	ImGui::DragFloat("Jump cut gravity", &jumpCutGravityScale_, 0.05f, 1.0f, 10.0f);
	ImGui::DragFloat2("Humanoid half size", &humanoidHalfSize_.x, 0.01f, 0.1f, 3.0f);
	ImGui::DragFloat2("Vehicle half size", &vehicleHalfSize_.x, 0.01f, 0.1f, 3.0f);
	ImGui::DragFloat("Fall limit", &fallLimit_, 0.1f, 0.0f, 100.0f);
	ImGui::DragFloat("Stick dead zone", &stickDeadZone_, 0.01f, 0.0f, 0.9f);
	ImGui::End();
#endif
}
