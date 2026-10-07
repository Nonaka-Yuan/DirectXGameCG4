#include "Player.h"
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;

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
	transform_.translation_ = { 0.0f, 1.0f, 0.0f };
	transform_.UpdateMatrix();
	transform_.TransferMatrix();
	velocityX_ = 0.0f;
	velocityY_ = 0.0f;
	isGrounded_ = true;
	groundY_ = transform_.translation_.y;
	mode_ = kHumanoid;
	facing_ = 1.0f;
	rushTimer_ = 0;
	rushCooldownTimer_ = 0;
	isInvincible_ = false;
	ReflectTransformation();

	model_ = Model::CreateSphere();

	bulletModel_ = Model::CreateSphere();
	bulletModel_->SetColor({ 0.2f, 0.5f, 1.0f, 1.0f });
	for (Bullet& bullet : bullets_) {
		bullet.transform.Initialize();
		bullet.velocityX = 0.0f;
		bullet.lifeTimer = 0;
	}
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
	for (Bullet& bullet : bullets_) {
		if (bullet.lifeTimer > 0) {
			continue;
		}
		// 体の中心（見た目の中心 = translation_.y + 足元補正）から、向いている側へ出す
		const float bodyCenterY = transform_.translation_.y + (transform_.scale_.y - 1.0f);
		bullet.transform.translation_ = {
			transform_.translation_.x + facing_ * muzzleOffsetX_,
			bodyCenterY + muzzleOffsetY_,
			transform_.translation_.z,
		};
		bullet.transform.scale_ = { bulletScale_, bulletScale_, bulletScale_ };
		bullet.velocityX = facing_ * bulletSpeed_;
		bullet.lifeTimer = bulletLifeFrames_;
		return;
	}
}

void Player::UpdateBullets() {
	for (Bullet& bullet : bullets_) {
		if (bullet.lifeTimer <= 0) {
			continue;
		}
		bullet.transform.translation_.x += bullet.velocityX;
		--bullet.lifeTimer;
		bullet.transform.UpdateMatrix();
		bullet.transform.TransferMatrix();
	}
}

void Player::StartRush() {
	rushTimer_ = rushFrames_;
	rushCooldownTimer_ = rushFrames_ + rushCooldownFrames_;
	velocityX_ = facing_ * rushSpeed_;
	isInvincible_ = true;
}

void Player::Transform() {
	if (mode_ == Mode::kHumanoid) {
		mode_ = Mode::kVehicle;
	} else {
		mode_ = Mode::kHumanoid;
	}
}

void Player::ReflectTransformation() {
	if (mode_ == Mode::kHumanoid) {
		// ここでの見た目の変化はリソース作成前の仮
		transform_.scale_ = { 1.0f, 1.5f, 1.0f };
	} else {
		transform_.scale_ = { 1.5f, 1.0f, 1.0f };
	}
}

void Player::Update() {
	const bool isRushing = rushTimer_ > 0;
	if (rushCooldownTimer_ > 0) {
		--rushCooldownTimer_;
	}

	if (isRushing) {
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

	transform_.translation_.x += velocityX_;

	// 端で止める。壁に押し付けたままだと速度が残って戻りが遅れるので、速度も 0 にする
	/*if (transform_.translation_.x > limitX_) {
		transform_.translation_.x = limitX_;
		velocityX_ = (velocityX_ < 0.0f) ? velocityX_ : 0.0f;
	} else if (transform_.translation_.x < -limitX_) {
		transform_.translation_.x = -limitX_;
		velocityX_ = (velocityX_ > 0.0f) ? velocityX_ : 0.0f;
	}*/

	// --- 変形 ---
	// 突進中は変形できない（突進を途中で切り上げて無敵だけ使う、を防ぐ）
	if (rushTimer_ == 0 && IsTransformTriggered()) {
		Transform();
		ReflectTransformation();
	}

	// --- 突進（乗り物形態で射撃ボタン） ---
	if (mode_ == Mode::kVehicle && rushTimer_ == 0 && rushCooldownTimer_ == 0 && IsShootTriggered()) {
		StartRush();
	}

	// --- 射撃（人型で射撃ボタン。押すたびに1発） ---
	if (mode_ == Mode::kHumanoid && IsShootTriggered()) {
		Shoot();
	}
	UpdateBullets();

	// --- ジャンプ（人型のみ） ---
	if (mode_ == Mode::kHumanoid && isGrounded_ && IsJumpTriggered()) {
		velocityY_ = jumpSpeed_;
		isGrounded_ = false;
	}

	if (!isGrounded_) {
		// 上昇中にボタンを離したら重力を強めて、上昇を早く切り上げる（押している長さで高さが変わる）
		const bool isCutting = velocityY_ > 0.0f && (mode_ == Mode::kVehicle || !IsJumpHeld());
		velocityY_ -= gravity_ * (isCutting ? jumpCutGravityScale_ : 1.0f);
		if (velocityY_ < -maxFallSpeed_) {
			velocityY_ = -maxFallSpeed_;
		}

		transform_.translation_.y += velocityY_;

		// 着地。めり込んだ分は戻す
		if (transform_.translation_.y <= groundY_) {
			transform_.translation_.y = groundY_;
			velocityY_ = 0.0f;
			isGrounded_ = true;
		}
	}

	// 形でスケールが変わっても足元が地面から動かないよう、見た目だけ中心を上げ下げする（球の半径を1として）。
	// 位置の本体（translation_）は変えないので、描いたあとに戻す
	const float footOffset = (transform_.scale_.y - 1.0f);
	transform_.translation_.y += footOffset;
	transform_.UpdateMatrix();
	transform_.TransferMatrix();
	transform_.translation_.y -= footOffset;
}

void Player::Draw(const Camera& camera) {
	Model::PreDraw();
	model_->Draw(transform_, camera);
	for (Bullet& bullet : bullets_) {
		if (bullet.lifeTimer > 0) {
			bulletModel_->Draw(bullet.transform, camera);
		}
	}
	Model::PostDraw();
}

void Player::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Player");
	ImGui::Text("x = %.2f  vx = %.3f", transform_.translation_.x, velocityX_);
	ImGui::Text("mode = %s", mode_ == kHumanoid ? "Humanoid" : "Vehicle");
	ImGui::Text("y = %.2f  vy = %.3f  grounded = %d", transform_.translation_.y, velocityY_, isGrounded_ ? 1 : 0);
	ImGui::Text("rush = %d  cooldown = %d  invincible = %d", rushTimer_, rushCooldownTimer_, isInvincible_ ? 1 : 0);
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
	ImGui::DragFloat("Limit X", &limitX_, 0.05f, 0.0f, 10.0f);
	ImGui::DragFloat("Stick dead zone", &stickDeadZone_, 0.01f, 0.0f, 0.9f);
	ImGui::End();
#endif
}
