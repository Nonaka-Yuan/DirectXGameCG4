#include "PauseScene.h"
#include "Game/Sound/SoundPlayer.h"

using namespace EwanEngine;

namespace {
	/// <summary>ポーズの項目</summary>
	enum PauseItem {
		kPauseResume = 0,
		kPauseToTitle,
		kPauseItemCount,
	};
}

void PauseScene::Initialize() {
	context_.ui.menu.SetItemCount(kPauseItemCount);

	SoundPlayer* sound = SoundPlayer::GetInstance();
	// **止めずに下げます。** 止めると開閉のたびに曲が頭へ戻ります
	sound->SetBgmDuck(GameContext::kPausedBgmScale);
	sound->Play("se_ui_pause_open");

	ApplyUi();
}

void PauseScene::ApplyUi() {
	context_.ui.banner.Apply(context_.layout.pauseBanner);
	context_.ui.veil.Apply(context_.layout.pauseVeil);
	context_.ui.ApplyMenu(context_.layout, context_.layout.pauseMenuTextures, kPauseItemCount, GetFrame());
}

void PauseScene::Update() {
	ApplyUi();

	// もう一度押したら閉じる。メニューを開くのと同じボタンで戻れるほうが手が迷いません
	if (GetFrame() > 1 && IsPausePressed()) {
		SoundPlayer::GetInstance()->Play("se_ui_pause_close");
		Scenes().Pop();
		return;
	}

	const int decided = context_.ui.menu.Update();
	if (decided < 0) {
		return;
	}

	switch (decided) {
	case kPauseResume:
		Scenes().Pop();
		break;
	case kPauseToTitle:
		Scenes().Change("Title");
		break;
	}
}

void PauseScene::Draw() {
	// 幕が先。見出しとメニューはその上へ（下の戦場は SceneManager が先に描いています）
	Sprite::PreDraw();
	context_.ui.veil.Draw();
	context_.ui.banner.Draw();
	context_.ui.DrawMenu();
	Sprite::PostDraw();
}
