#include "PlayerController.h"
#include <algorithm>
#include <cmath>

using namespace EwanEngine;
using namespace MyMath;

void PlayerController::Initialize(int32_t padIndex) {
	input_ = Input::GetInstance();
	padIndex_ = padIndex;
}

void PlayerController::Update() {
	// 前フレームの内容は毎回破棄する（押しっぱなしフラグも作り直す）
	command_ = InputCommand{};

	ReadKeyboard();
	ReadGamePad();

	// 移動入力の長さを1に丸める（斜め入力で速くならないように）
	float length = std::sqrt(command_.move.x * command_.move.x + command_.move.y * command_.move.y);
	if (length > 1.0f) {
		command_.move.x /= length;
		command_.move.y /= length;
	} else if (length < kMoveDeadZone) {
		command_.move = { 0.0f, 0.0f };
	}

	UpdateStepDetection();
	UpdateJumpDetection();
}

void PlayerController::ReadKeyboard() {
	// WASD で移動（y が前後）
	if (input_->PushKey(DIK_W)) { command_.move.y += 1.0f; }
	if (input_->PushKey(DIK_S)) { command_.move.y -= 1.0f; }
	if (input_->PushKey(DIK_D)) { command_.move.x += 1.0f; }
	if (input_->PushKey(DIK_A)) { command_.move.x -= 1.0f; }

	// 矢印キーでカメラ操作
	if (input_->PushKey(DIK_RIGHT)) { command_.look.x += 1.0f; }
	if (input_->PushKey(DIK_LEFT)) { command_.look.x -= 1.0f; }
	if (input_->PushKey(DIK_UP)) { command_.look.y += 1.0f; }
	if (input_->PushKey(DIK_DOWN)) { command_.look.y -= 1.0f; }

	command_.jump |= input_->PushKey(DIK_SPACE);
	command_.shot |= input_->PushKey(DIK_J);
	command_.melee |= input_->PushKey(DIK_K);
	command_.sub |= input_->PushKey(DIK_L);
	command_.special |= input_->PushKey(DIK_I);

	command_.jumpTrigger |= input_->TriggerKey(DIK_SPACE);
	command_.shotTrigger |= input_->TriggerKey(DIK_J);
	command_.meleeTrigger |= input_->TriggerKey(DIK_K);
	command_.subTrigger |= input_->TriggerKey(DIK_L);
	command_.specialTrigger |= input_->TriggerKey(DIK_I);

	// 左シフトは専用のステップボタン（ダブルタップが苦手な人向け）。
	// 押しっぱなしはステップを伸ばすのに使う
	command_.step |= input_->PushKey(DIK_LSHIFT);
	command_.stepTrigger |= input_->TriggerKey(DIK_LSHIFT);
	command_.targetSwitchTrigger |= input_->TriggerKey(DIK_TAB);
}

void PlayerController::ReadGamePad() {
	XINPUT_STATE current{};
	XINPUT_STATE previous{};

	if (!input_->GetJoystickState(padIndex_, current)) {
		return; // パッド未接続。キーボードだけで動かす
	}
	// 前フレームが取れない場合はトリガー判定だけ諦めて押しっぱなしは拾う
	bool hasPrevious = input_->GetJoystickStatePrevious(padIndex_, previous);

	auto isPressed = [&](WORD button) { return (current.Gamepad.wButtons & button) != 0; };
	auto isTriggered = [&](WORD button) {
		if (!hasPrevious) { return false; }
		return isPressed(button) && (previous.Gamepad.wButtons & button) == 0;
	};

	// --- スティック ---
	command_.move.x += NormalizeStick(current.Gamepad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
	command_.move.y += NormalizeStick(current.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
	command_.look.x += NormalizeStick(current.Gamepad.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
	command_.look.y += NormalizeStick(current.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);

	// --- 十字キー ---
	// スティックと同じ move へ足す。長さは Update の最後で1に丸めるので、
	// スティックと同時に入れても速くなりません。
	// デジタル入力なので方向がぶれず、ダブルタップのステップが素直に出ます
	if (isPressed(XINPUT_GAMEPAD_DPAD_UP)) { command_.move.y += 1.0f; }
	if (isPressed(XINPUT_GAMEPAD_DPAD_DOWN)) { command_.move.y -= 1.0f; }
	if (isPressed(XINPUT_GAMEPAD_DPAD_RIGHT)) { command_.move.x += 1.0f; }
	if (isPressed(XINPUT_GAMEPAD_DPAD_LEFT)) { command_.move.x -= 1.0f; }

	// --- ボタン ---
	// アーケードの4ボタン配置に合わせて、○（B）はサーチ切り替えです。
	// 押し出されたサブ射撃はR1へ移してあります
	command_.jump |= isPressed(XINPUT_GAMEPAD_A);
	command_.shot |= isPressed(XINPUT_GAMEPAD_X);
	command_.melee |= isPressed(XINPUT_GAMEPAD_Y);
	command_.sub |= isPressed(XINPUT_GAMEPAD_RIGHT_SHOULDER);
	command_.special |= current.Gamepad.bRightTrigger >= kTriggerThreshold;

	command_.jumpTrigger |= isTriggered(XINPUT_GAMEPAD_A);
	command_.shotTrigger |= isTriggered(XINPUT_GAMEPAD_X);
	command_.meleeTrigger |= isTriggered(XINPUT_GAMEPAD_Y);
	command_.subTrigger |= isTriggered(XINPUT_GAMEPAD_RIGHT_SHOULDER);
	if (hasPrevious) {
		command_.specialTrigger |= (current.Gamepad.bRightTrigger >= kTriggerThreshold) &&
			(previous.Gamepad.bRightTrigger < kTriggerThreshold);
	}

	// ○ = サーチ切り替え
	command_.targetSwitchTrigger |= isTriggered(XINPUT_GAMEPAD_B);

	// L1 = ステップ。押しっぱなしはステップを伸ばす
	command_.step |= isPressed(XINPUT_GAMEPAD_LEFT_SHOULDER);
	command_.stepTrigger |= isTriggered(XINPUT_GAMEPAD_LEFT_SHOULDER);
}

void PlayerController::UpdateStepDetection() {
	int direction = QuantizeDirection(command_.move);

	if (framesSinceTap_ < 9999) {
		++framesSinceTap_;
	}

	// 「入れ直した瞬間」だけをタップとして数える
	bool isNewTap = (direction != -1 && direction != previousDirection_);
	if (isNewTap) {
		if (direction == lastTapDirection_ && framesSinceTap_ <= kDoubleTapFrames) {
			command_.stepTrigger = true;
			// 入れっぱなしのあいだはステップを伸ばす。ボタンで出したステップと同じ扱い
			stepHoldDirection_ = direction;
			// 3回目が即ステップにならないようリセットする
			lastTapDirection_ = -1;
			framesSinceTap_ = 9999;
		} else {
			lastTapDirection_ = direction;
			framesSinceTap_ = 0;
		}
	}

	// ダブルタップで出したステップは、その方向を入れ続けているあいだ伸びる。
	// 方向を変えたり離したりした時点で打ち切る
	if (stepHoldDirection_ != -1) {
		if (direction == stepHoldDirection_) {
			command_.step = true;
		} else {
			stepHoldDirection_ = -1;
		}
	}

	previousDirection_ = direction;
}

void PlayerController::UpdateJumpDetection() {
	// このフレームに来た生の押下を退避し、jumpTrigger は一度伏せる。
	// 出すと決まったときにだけ、ここから改めて立て直す
	const bool rawJumpTrigger = command_.jumpTrigger;
	command_.jumpTrigger = false;

	if (pendingJumpFrames_ >= 0) {
		++pendingJumpFrames_;
	}

	if (rawJumpTrigger) {
		if (pendingJumpFrames_ >= 0) {
			// 猶予内の2度目。保留していたジャンプは発火させずに捨て、ブーストだけを出す
			command_.boostDashTrigger = true;
			// 3度目が続けて成立しないように記録を切る
			pendingJumpFrames_ = -1;
			return;
		}

		// 1度目。2度目が来るかどうか確定するまで発火を待たせる
		pendingJumpFrames_ = 0;
		return;
	}

	// 猶予を過ぎた = 2度目は来なかった。ここで単押しのジャンプとして出す
	if (pendingJumpFrames_ >= kJumpDoubleTapFrames) {
		command_.jumpTrigger = true;
		pendingJumpFrames_ = -1;
	}
}

float PlayerController::NormalizeStick(SHORT value, SHORT deadZone) {
	float magnitude = static_cast<float>(std::abs(value));
	if (magnitude <= static_cast<float>(deadZone)) {
		return 0.0f;
	}
	// デッドゾーンの外側を 0〜1 に引き伸ばす（境界で値が飛ばないように）
	constexpr float kStickMax = 32767.0f;
	float normalized = (magnitude - static_cast<float>(deadZone)) / (kStickMax - static_cast<float>(deadZone));
	normalized = std::clamp(normalized, 0.0f, 1.0f);
	return (value < 0) ? -normalized : normalized;
}

int PlayerController::QuantizeDirection(const Vector2& move) {
	if (std::abs(move.x) < kMoveDeadZone && std::abs(move.y) < kMoveDeadZone) {
		return -1;
	}
	if (std::abs(move.y) >= std::abs(move.x)) {
		return (move.y > 0.0f) ? 0 : 1; // 前 / 後
	}
	return (move.x > 0.0f) ? 2 : 3;     // 右 / 左
}
