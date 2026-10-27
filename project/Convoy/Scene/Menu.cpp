#include "Menu.h"
#include "Sound/SoundPlayer.h"
#include <cmath>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr Vector4 kNormalColor = { 1.0f, 1.0f, 1.0f, 0.75f };
	constexpr Vector4 kSelectedColor = { 1.0f, 0.88f, 0.25f, 1.0f };
	constexpr Vector4 kShadowColor = { 0.0f, 0.0f, 0.0f, 0.6f };
	constexpr Vector2 kShadowOffset = { 3.0f, 4.0f };
	/// <summary>▶ と項目の間（ピクセル）</summary>
	constexpr float kCursorGap = 24.0f;
	/// <summary>スティックをどれだけ倒したら1つ動かすか（0〜1）</summary>
	constexpr float kStickThreshold = 0.5f;

	bool IsPadTriggered(WORD button) {
		Input* input = Input::GetInstance();
		XINPUT_STATE pad = {};
		XINPUT_STATE previous = {};
		if (input->GetJoystickState(0, pad) && input->GetJoystickStatePrevious(0, previous)) {
			return (pad.Gamepad.wButtons & button) != 0 && (previous.Gamepad.wButtons & button) == 0;
		}
		return false;
	}

	/// <summary>左スティックの上下。上なら -1、下なら 1、真ん中なら 0</summary>
	int GetStickDirection() {
		XINPUT_STATE pad = {};
		if (!Input::GetInstance()->GetJoystickState(0, pad)) {
			return 0;
		}
		const float y = static_cast<float>(pad.Gamepad.sThumbLY) / 32768.0f;
		if (y > kStickThreshold) {
			return -1;
		}
		if (y < -kStickThreshold) {
			return 1;
		}
		return 0;
	}
}

void Menu::Initialize(Font* font, const std::vector<std::string>& items, const Vector2& center, float spacing) {
	items_.clear();
	for (size_t i = 0; i < items.size(); ++i) {
		auto text = std::make_unique<Text>();
		text->SetFont(font);
		text->SetText(items[i]);
		text->SetAnchor({ 0.5f, 0.5f });
		text->SetPosition({ center.x, center.y + spacing * static_cast<float>(i) });
		text->SetShadow(kShadowOffset, kShadowColor);
		items_.push_back(std::move(text));
	}
	cursor_.SetFont(font);
	cursor_.SetText("▶");
	cursor_.SetAnchor({ 1.0f, 0.5f });
	cursor_.SetShadow(kShadowOffset, kShadowColor);
	selected_ = 0;
	timer_ = 0;
	// 開いた瞬間に倒しっぱなしのスティックで動かないように
	previousStick_ = GetStickDirection();
}

int Menu::Update(bool acceptsInput) {
	++timer_;
	const int count = static_cast<int>(items_.size());
	if (count == 0) {
		return -1;
	}

	const int stick = GetStickDirection();
	const bool stickTriggered = stick != 0 && stick != previousStick_;
	previousStick_ = stick;
	if (!acceptsInput) {
		return -1;
	}

	Input* input = Input::GetInstance();
	int move = 0;
	if (input->TriggerKey(DIK_W) || input->TriggerKey(DIK_UP) || IsPadTriggered(XINPUT_GAMEPAD_DPAD_UP) || (stickTriggered && stick < 0)) {
		move = -1;
	}
	if (input->TriggerKey(DIK_S) || input->TriggerKey(DIK_DOWN) || IsPadTriggered(XINPUT_GAMEPAD_DPAD_DOWN) || (stickTriggered && stick > 0)) {
		move = 1;
	}
	if (move != 0) {
		// 端まで行ったら反対の端へ回る
		selected_ = (selected_ + move + count) % count;
		timer_ = 0;
		SoundPlayer::GetInstance()->Play("se_ui_cursor");
	}

	if (input->TriggerKey(DIK_J) || input->TriggerKey(DIK_SPACE) || input->TriggerKey(DIK_RETURN) ||
		IsPadTriggered(XINPUT_GAMEPAD_A) || IsPadTriggered(XINPUT_GAMEPAD_START)) {
		SoundPlayer::GetInstance()->Play("se_ui_decide");
		return selected_;
	}
	return -1;
}

void Menu::Draw() {
	if (items_.empty()) {
		return;
	}
	// 選んでいる項目は少し脈打つ
	const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(timer_) * 2.0f * std::numbers::pi_v<float> / 50.0f);
	for (size_t i = 0; i < items_.size(); ++i) {
		Text& item = *items_[i];
		const bool isSelected = static_cast<int>(i) == selected_;
		Vector4 color = isSelected ? kSelectedColor : kNormalColor;
		color.w *= alpha_;
		item.SetColor(color);
		item.SetScale(isSelected ? 1.0f + 0.04f * pulse : 1.0f);
		item.Update();
	}

	// ▶ は選んでいる項目の左。脈に合わせて少し左右に揺れる
	const Text& selected = *items_[selected_];
	cursor_.SetPosition({ selected.GetPosition().x - selected.GetSize().x * 0.5f - kCursorGap - 8.0f * pulse, selected.GetPosition().y });
	cursor_.SetColor({ kSelectedColor.x, kSelectedColor.y, kSelectedColor.z, alpha_ });
	cursor_.Update();

	for (auto& item : items_) {
		item->Draw();
	}
	cursor_.Draw();
}
