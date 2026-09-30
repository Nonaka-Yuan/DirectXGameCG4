#include "TitleScene.h"
#include "Game/Sound/SoundPlayer.h"

using namespace EwanEngine;

namespace {
	/// <summary>タイトルの項目</summary>
	enum TitleItem {
		kTitleStart = 0,
		kTitlePractice,
		kTitleQuit,
		kTitleItemCount,
	};
}

void TitleScene::Initialize() {
	state_ = State::Attract;
	stateFrame_ = 0;

	SoundPlayer* sound = SoundPlayer::GetInstance();
	sound->SetBgmDuck(1.0f);
	sound->PlayBgm("bgm_title");

	ApplyUi();
}

void TitleScene::EnterMenu() {
	state_ = State::Menu;
	stateFrame_ = 0;
	context_.ui.menu.SetItemCount(kTitleItemCount);
	// **同じ曲を指し直しても切れません**（`PlayBgm` が見ています）
	SoundPlayer::GetInstance()->PlayBgm("bgm_title");
}

void TitleScene::ApplyUi() {
	context_.ui.banner.Apply(context_.layout.titleLogo);

	if (state_ == State::Attract) {
		context_.ui.prompt.Apply(context_.layout.titlePrompt);
	} else {
		context_.ui.ApplyMenu(context_.layout, context_.layout.titleMenuTextures, kTitleItemCount, stateFrame_);
	}
}

void TitleScene::Update() {
	++stateFrame_;

	context_.titleStage.Update(context_.layout.titleStage);
	ApplyUi();

	// 暗転中はメニューを受けない。**もう行き先は決まっています**
	if (Scenes().IsTransitioning()) {
		return;
	}

	SceneMenu& menu = context_.ui.menu;

	if (state_ == State::Attract) {
		// 入った最初のフレームは見送る。決定ボタンで戻ってきたとき、
		// その押下をそのまま拾って一瞬でメニューが開いてしまう。
		// **メンバ経由で呼びます。** どちらのデバイスで押したかをここで覚えて、
		// 次の画面の決定ボタンの絵に使います
		if (stateFrame_ > 1 && menu.IsAnyButtonPressed()) {
			EnterMenu();
		}
		return;
	}

	const int decided = menu.Update();
	if (decided < 0) {
		return;
	}

	// **すぐには始めません。** 暗転してから戦場を組み立てます（遷移は登録時に決めてあります）
	switch (decided) {
	case kTitleStart:    Scenes().Change("Battle");   break;
	case kTitlePractice: Scenes().Change("Practice"); break;
	case kTitleQuit:     Scenes().RequestQuit();      break;
	}
}

void TitleScene::Draw() {
	// 戦場は描きません（まだ初期化直後の絵なので）。空と、置いてあれば3Dの絵
	context_.titleStage.Draw();

	Sprite::PreDraw();
	context_.ui.banner.Draw();
	if (state_ == State::Attract) {
		context_.ui.prompt.Draw();
	} else {
		context_.ui.DrawMenu();
	}
	Sprite::PostDraw();
}
