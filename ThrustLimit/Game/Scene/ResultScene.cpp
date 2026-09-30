#include "ResultScene.h"
#include "CockpitTransition.h"
#include "Game/Sound/SoundPlayer.h"
#include <algorithm>

using namespace EwanEngine;

namespace {
	/// <summary>結果の項目</summary>
	enum ResultItem {
		kResultRetry = 0,
		kResultToTitle,
		kResultItemCount,
	};
}

void ResultScene::Initialize() {
	state_ = State::Settle;
	stateFrame_ = 0;
	veilFrame_ = 0;
	drawsVeil_ = false;

	SoundPlayer* sound = SoundPlayer::GetInstance();
	sound->Play("se_result_appear");
	sound->PlayBgm(
		(context_.world.GetResult() == BattleWorld::Result::Clear)
			? "bgm_result_clear"
			: "bgm_result_failed");

	ApplyBanner();
}

void ResultScene::ApplyBanner() {
	const bool isClear = (context_.world.GetResult() == BattleWorld::Result::Clear);
	context_.ui.banner.Apply(isClear ? context_.layout.resultClear : context_.layout.resultFailed);
}

void ResultScene::Update() {
	++stateFrame_;

	if (state_ == State::Settle) {
		// **入力だけ止めて、戦場は動かし続けます。** 爆発も飛んでいる弾も進みます
		context_.world.Update(false);

		ApplyBanner();
		drawsVeil_ = AdvanceVeil();

		if (stateFrame_ >= context_.layout.resultSettleFrames) {
			state_ = State::Menu;
			stateFrame_ = 0;
			context_.ui.menu.SetItemCount(kResultItemCount);
		}
		return;
	}

	// **ここから戦場を止めます。** Update を呼ばず、描くだけにします
	ApplyBanner();
	// 決着から数え続けているので、ここへ来た時点の濃さから滑らかに続きます
	drawsVeil_ = AdvanceVeil();
	context_.ui.ApplyMenu(context_.layout, context_.layout.resultMenuTextures, kResultItemCount, stateFrame_);

	const int decided = context_.ui.menu.Update();
	if (decided < 0) {
		return;
	}

	switch (decided) {
	case kResultRetry:
		// 暗転は挟まず、扉だけ閉じた状態から。種を進めるので、同じ配置の繰り返しにはなりません
		Scenes().Change("Battle", std::make_unique<CockpitTransition>(context_, false));
		break;
	case kResultToTitle:
		Scenes().Change("Title");
		break;
	}
}

bool ResultScene::AdvanceVeil() {
	++veilFrame_;

	const float target = context_.layout.resultVeil.color.w;
	if (target <= 0.0f) {
		return false; // 幕そのものが要らない設定
	}

	// 行き先まで寄せる割合。**行き着いたらそこで止まります**（真っ黒にはしません）
	float rate = 1.0f;
	if (context_.layout.resultVeilFrames > 0) {
		rate = static_cast<float>(veilFrame_) / static_cast<float>(context_.layout.resultVeilFrames);
		rate = std::clamp(rate, 0.0f, 1.0f);
		// 入りと終わりを緩める。一定速度で濃くすると、始まりと止まりが目に付きます
		rate = rate * rate * (3.0f - 2.0f * rate);
	}

	SceneRect rect = context_.layout.resultVeil;
	rect.color.w = target * rate;
	context_.ui.veil.Apply(rect);
	return rect.color.w > 0.0f;
}

void ResultScene::Draw() {
	context_.world.Draw();

	// 幕が先。**戦場とHUDを沈めて、見出しとメニューをその上へ**
	Sprite::PreDraw();
	if (drawsVeil_) {
		context_.ui.veil.Draw();
	}
	context_.ui.banner.Draw();
	if (state_ == State::Menu) {
		context_.ui.DrawMenu();
	}
	Sprite::PostDraw();
}
