#include "BattleScene.h"
#include "PauseScene.h"
#include "ResultScene.h"
#include "Game/Sound/SoundPlayer.h"

using namespace EwanEngine;

void BattleScene::Initialize() {
	context_.world.Reset(mode_, context_.NextWaveSeed());

	SoundPlayer* sound = SoundPlayer::GetInstance();
	// 「ミッション開始」。**決定音とは別**で、実際に戦闘が始まる瞬間に鳴らします
	sound->Play("se_ui_start");
	sound->SetBgmDuck(1.0f);
	sound->PlayBgm("bgm_battle");
}

void BattleScene::OnUncovered() {
	SoundPlayer* sound = SoundPlayer::GetInstance();
	sound->SetBgmDuck(1.0f);
	sound->PlayBgm("bgm_battle");
}

void BattleScene::Update() {
	// **ポーズを先に見ます。** 後にすると、開いた同じフレームに戦場が1回進みます。
	// 扉が開いている途中は開けません（扉がポーズの上に重なって見えるため）
	if (!Scenes().IsTransitioning() && IsPausePressed()) {
		Scenes().Push(std::make_unique<PauseScene>(context_));
		return;
	}

	// 扉が開くあいだも戦場は動かしたまま（止めると、開いた瞬間に敵が飛びます）
	context_.world.Update(true);

	// 練習は決着しません（`BattleWorld` が常に None を返します）
	if (context_.world.GetResult() != BattleWorld::Result::None) {
		Scenes().Change(std::make_unique<ResultScene>(context_));
	}
}

void BattleScene::Draw() {
	context_.world.Draw();
}
