#include "SceneUiKit.h"

using namespace EwanEngine;

float OpenRate(int frame, int frames, float overshoot) {
	if (frames <= 0) {
		return 1.0f; // 演出なし。出た瞬間から全開
	}
	if (frame <= 0) {
		return 0.0f;
	}
	if (frame >= frames) {
		return 1.0f;
	}

	const float t = static_cast<float>(frame) / static_cast<float>(frames);
	const float u = t - 1.0f;
	return 1.0f + (overshoot + 1.0f) * u * u * u + overshoot * u * u;
}

bool IsPausePressed() {
	Input* input = Input::GetInstance();
	if (input->TriggerKey(DIK_ESCAPE)) {
		return true;
	}

	XINPUT_STATE current{};
	XINPUT_STATE previous{};
	if (!input->GetJoystickState(0, current) || !input->GetJoystickStatePrevious(0, previous)) {
		return false;
	}
	const bool now = (current.Gamepad.wButtons & XINPUT_GAMEPAD_START) != 0;
	const bool before = (previous.Gamepad.wButtons & XINPUT_GAMEPAD_START) != 0;
	return now && !before;
}

void SceneUiKit::Initialize() {
	banner.Initialize();
	prompt.Initialize();
	decideGuide.Initialize();
	veil.Initialize();
	transitionVeil.Initialize();
	for (SceneSprite& door : battleDoors) {
		door.Initialize();
	}
	for (SceneSprite& item : menuItems) {
		item.Initialize();
	}
}

void SceneUiKit::ApplyMenu(const SceneLayout& layout, const std::string* textures, int count, int frame) {
	// 右下の「決定」。**メニューのある画面にだけ出したい**ので、ここに置いています
	{
		SceneRect rect = layout.decideGuide;
		const std::string& texture = layout.decideTextures[menu.UsesGamepad() ? 1 : 0];
		if (!texture.empty()) {
			rect.texture = texture;
		}
		// 絵が無いなら描かない。**案内が無いのに枠だけ出ていると意味が読めません**
		drawsDecideGuide = !rect.texture.empty();
		decideGuide.Apply(rect);
	}

	menuItemCount = (count < static_cast<int>(menuItems.size()))
		? count
		: static_cast<int>(menuItems.size());

	for (int i = 0; i < menuItemCount; ++i) {
		SceneRect rect = layout.menuItem;
		rect.position.x += i * layout.menuRowOffset.x;
		rect.position.y += i * layout.menuRowOffset.y;

		// 項目ごとの絵。空なら menuItem の絵（＝白い矩形）のまま
		if (!textures[i].empty()) {
			rect.texture = textures[i];
		}

		// 絵を項目ごとに分けるまでは、色だけが「どれを選んでいるか」の手がかりです
		rect.color = menu.IsSelected(i) ? layout.menuSelectedColor : layout.menuNormalColor;

		// 中心を動かさずに広げる。**1つずつ遅らせて、順に開いて見えるようにする**
		const int openFrame = frame - i * layout.menuOpenDelayFrames;
		const float rate = OpenRate(openFrame, layout.menuOpenFrames, layout.menuOpenOvershoot);

		// 高さは既定では開かない（字が横長なので、横だけのほうが読み始めが早い）
		const float heightRate = 1.0f + (rate - 1.0f) * layout.menuOpenHeightRate;

		const MyMath::Vector2 full = rect.size;
		rect.size = { full.x * rate, full.y * heightRate };
		// 縮んだぶんの半分だけ寄せると、中心が動かない
		rect.position.x += (full.x - rect.size.x) * 0.5f;
		rect.position.y += (full.y - rect.size.y) * 0.5f;

		menuItems[static_cast<size_t>(i)].Apply(rect);
	}
}

void SceneUiKit::DrawMenu() {
	for (int i = 0; i < menuItemCount; ++i) {
		menuItems[static_cast<size_t>(i)].Draw();
	}

	// 決定の案内。**項目が出ている画面だけ**
	if (menuItemCount > 0 && drawsDecideGuide) {
		decideGuide.Draw();
	}
}
