#include "SceneUi.h"

#include <algorithm>
#include <filesystem>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>絵が無いときに貼る1x1の白</summary>
	constexpr const char* kWhiteTexture = "resources/white1x1.png";

	/// <summary>
	/// 絵のパスを、実際に読める形へ均します。
	/// </summary>
	/// <remarks>
	/// **存在しないパスで落とさないための関門です。** `TextureManager::Load` は
	/// 読めなかった時点で assert します。素材を置く前にパスだけ先に書いてしまうことは
	/// よくあるので、無ければ黙って白へ落とします。
	/// </remarks>
	std::string ResolveTexture(const std::string& path) {
		if (path.empty()) {
			return kWhiteTexture;
		}
		std::error_code error;
		if (!std::filesystem::exists(path, error)) {
			return kWhiteTexture;
		}
		return path;
	}
}

void SceneSprite::Initialize() {
	handle_ = TextureManager::GetInstance()->Load(kWhiteTexture);
	loadedTexture_ = kWhiteTexture;

	sprite_ = Sprite::Create(handle_, { 0.0f, 0.0f });
	sprite_->SetAnchorPoint({ 0.0f, 0.0f });
}

void SceneSprite::Apply(const SceneRect& rect) {
	if (!sprite_) {
		return;
	}

	// 絵が変わったときだけ読み直す。TextureManager がパスでキャッシュしているので
	// 読み直し自体は安いが、毎フレーム存在確認までするのは無駄
	const std::string resolved = ResolveTexture(rect.texture);
	if (resolved != loadedTexture_) {
		handle_ = TextureManager::GetInstance()->Load(resolved);
		loadedTexture_ = resolved;
	}

	Vector2 size = rect.size;
	if (rect.keepAspect) {
		// 幅だけ枠から取り、高さは絵に合わせる。**比の違う絵に差し替えても潰れません**
		const float aspect = TextureManager::GetInstance()->GetTextureAspect(handle_);
		if (aspect > 0.0001f) {
			size.y = size.x / aspect;
		}
	}

	sprite_->SetPosition(rect.position);
	sprite_->SetSize(size);
	sprite_->SetColor(rect.color);
	sprite_->Update();
}

void SceneSprite::Draw() {
	if (sprite_) {
		sprite_->Draw(handle_);
	}
}

void SceneMenu::SetItemCount(int count) {
	itemCount_ = (std::max)(count, 0);
	cursor_ = 0;
	// 前の画面で入れっぱなしだった方向を持ち越さない。
	// 持ち越すと、開いた瞬間にカーソルが1つ飛びます
	wasVerticalHeld_ = true;
}

int SceneMenu::ReadVertical() {
	Input* input = Input::GetInstance();

	int direction = 0;
	if (input->PushKey(DIK_W) || input->PushKey(DIK_UP)) { direction -= 1; }
	if (input->PushKey(DIK_S) || input->PushKey(DIK_DOWN)) { direction += 1; }

	// キーボードで動かした時点でキーボード扱い。パッド側で上書きされることもある
	if (direction != 0) { usesGamepad_ = false; }

	XINPUT_STATE pad{};
	if (input->GetJoystickState(0, pad)) {
		int padDirection = 0;
		if ((pad.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_UP) != 0) { padDirection -= 1; }
		if ((pad.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0) { padDirection += 1; }

		// スティックも拾う。深めのしきい値にして、傾けたまま連続で流れないようにする
		constexpr SHORT kStickThreshold = 16000;
		if (pad.Gamepad.sThumbLY > kStickThreshold) { padDirection -= 1; }
		if (pad.Gamepad.sThumbLY < -kStickThreshold) { padDirection += 1; }

		if (padDirection != 0) { usesGamepad_ = true; }
		direction += padDirection;
	}

	// 押した瞬間だけ通す。押しっぱなしで走り抜けるのを防ぐ
	const bool held = (direction != 0);
	const int result = (held && !wasVerticalHeld_) ? direction : 0;
	wasVerticalHeld_ = held;
	return (result > 0) ? 1 : ((result < 0) ? -1 : 0);
}

bool SceneMenu::IsAnyButtonPressed() { // NOLINT: 状態（最後に触ったデバイス）を覚えるので非static
	Input* input = Input::GetInstance();

	// 方向は含めない。含めると、押しっぱなしのまま次の画面へ抜けてしまう
	if (input->TriggerKey(DIK_SPACE) || input->TriggerKey(DIK_RETURN)
		|| input->TriggerKey(DIK_J) || input->TriggerKey(DIK_K)) {
		usesGamepad_ = false;
		return true;
	}

	XINPUT_STATE current{};
	XINPUT_STATE previous{};
	if (!input->GetJoystickState(0, current) || !input->GetJoystickStatePrevious(0, previous)) {
		return false;
	}

	constexpr WORD kAnyFaceButton =
		XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_START;

	const WORD pressedNow = current.Gamepad.wButtons & kAnyFaceButton;
	const WORD pressedBefore = previous.Gamepad.wButtons & kAnyFaceButton;
	if (pressedNow != 0 && pressedBefore == 0) {
		usesGamepad_ = true;
		return true;
	}
	return false;
}

int SceneMenu::Update() {
	if (itemCount_ <= 0) {
		return -1;
	}

	const int step = ReadVertical();
	if (step != 0) {
		// 端で折り返す。項目が少ないので、行き止まりより回るほうが速い
		cursor_ = (cursor_ + step + itemCount_) % itemCount_;
	}

	Input* input = Input::GetInstance();

	bool decided = input->TriggerKey(DIK_SPACE) || input->TriggerKey(DIK_RETURN);
	if (decided) { usesGamepad_ = false; }

	XINPUT_STATE current{};
	XINPUT_STATE previous{};
	if (input->GetJoystickState(0, current) && input->GetJoystickStatePrevious(0, previous)) {
		const bool now = (current.Gamepad.wButtons & XINPUT_GAMEPAD_A) != 0;
		const bool before = (previous.Gamepad.wButtons & XINPUT_GAMEPAD_A) != 0;
		if (now && !before) { usesGamepad_ = true; }
		decided = decided || (now && !before);
	}

	return decided ? cursor_ : -1;
}
