#include "SceneUi.h"
#include "Game/Sound/SoundPlayer.h"

#include <algorithm>
#include <filesystem>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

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

#ifdef _DEBUG
	// ImGuiに文字を打っているあいだは拾わない。**レイアウトを詰めている途中で、
	// 数字を打つたびにメニューへ抜けてしまいます**
	if (ImGui::GetIO().WantCaptureKeyboard) {
		return false;
	}
#endif

	// **拾うキーを並べません。** 並べると必ず漏れます（実際「反応しないボタンがある」
	// という形で出ました）。「なにか押してください」なのだから、全部を1度に見るのが正解です。
	//
	// 押した瞬間だけ通るので、方向キーを含めても押しっぱなしで次の画面へは抜けません
	// （メニュー側も `SetItemCount` で入りっぱなしの方向を1度捨てています）。
	// スティックの傾きだけは除いてあります（中央からずれたパッドで勝手に進むため）
	// 押した合図は決定音。**「ミッション開始」はここではなく、戦闘が始まる瞬間**です
	if (input->IsAnyKeyTriggered()) {
		usesGamepad_ = false;
		SoundPlayer::GetInstance()->Play("se_ui_decide");
		return true;
	}
	if (input->IsAnyGamepadButtonTriggered()) {
		usesGamepad_ = true;
		SoundPlayer::GetInstance()->Play("se_ui_decide");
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
		SoundPlayer::GetInstance()->Play("se_ui_cursor");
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

	if (decided) {
		SoundPlayer::GetInstance()->Play("se_ui_decide");
	}
	return decided ? cursor_ : -1;
}
