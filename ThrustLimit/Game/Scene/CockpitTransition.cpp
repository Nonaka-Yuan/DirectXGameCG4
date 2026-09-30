#include "CockpitTransition.h"
#include "Game/Sound/SoundPlayer.h"
#include <algorithm>

using namespace EwanEngine;

CockpitTransition::CockpitTransition(GameContext& context, bool fadeOut)
	: context_(context), fadeOut_(fadeOut) {
	if (fadeOut_) {
		// 戦闘の曲をここで読んでおく。**初回は展開に1秒ほどかかります。**
		// 扉が開く瞬間に読むと、いちばん見せたいところで固まります
		SoundPlayer::GetInstance()->Preload("bgm_battle");
	}
}

int CockpitTransition::GetFrames(Stage stage) const {
	if (stage == Stage::Out) {
		return fadeOut_ ? (std::max)(context_.layout.transitionFadeFrames, 1) : 0;
	}
	// 0以下なら扉を出しません
	return (std::max)(context_.layout.battleDoorFrames, 0);
}

void CockpitTransition::Update(Stage stage, int frame) {
	if (stage != Stage::Out) {
		return;
	}
	// 曲も一緒に引く。**暗転し切ってから止める**ので、無音の間ができません
	const float rate = static_cast<float>(frame) / static_cast<float>(GetFrames(Stage::Out));
	SoundPlayer::GetInstance()->SetBgmDuck(1.0f - std::clamp(rate, 0.0f, 1.0f));
}

void CockpitTransition::OnCovered() {
	if (!fadeOut_) {
		return; // 扉だけのときは曲を切らない（次の曲へは PlayBgm が繋ぎます）
	}
	// 真っ暗になった。ここで曲を切って、戦闘の曲をすぐ始められるようにする
	SoundPlayer* sound = SoundPlayer::GetInstance();
	sound->SetBgmDuck(1.0f);
	sound->StopBgm(0);
}

void CockpitTransition::Draw(Stage stage, int frame) {
	const SceneLayout& layout = context_.layout;
	SceneUiKit& ui = context_.ui;

	Sprite::PreDraw();

	if (stage == Stage::Out) {
		// 前の画面はそのまま描かれています。**上から幕を濃くしていくだけ**
		const float rate = std::clamp(
			static_cast<float>(frame) / static_cast<float>(GetFrames(Stage::Out)), 0.0f, 1.0f);
		SceneRect rect = layout.transitionVeil;
		rect.color.w = layout.transitionVeil.color.w * rate;
		ui.transitionVeil.Apply(rect);
		ui.transitionVeil.Draw();
	} else {
		// 扉。**切り替えた直後（frame 0）は閉じ切った状態**です。まだ誰も更新していない
		// カメラと姿勢の戦場を、1フレームだけ素通しで見せないため
		const int frames = GetFrames(Stage::In);
		if (frames > 0 && frame <= frames) {
			// 減速しながら開く（行き過ぎは無し。扉が戻って見えます）
			const float rate = OpenRate(frame, frames, 0.0f);

			// 開いた距離。**片方の高さがそのまま開く距離**です（画面の半分ずつ外へ）
			const float offset = layout.battleDoor.size.y * rate;

			// 上は上へ、下は下へ。真ん中から割れて見えます
			SceneRect top = layout.battleDoor;
			top.position.y -= offset;
			ui.battleDoors[0].Apply(top);

			SceneRect bottom = layout.battleDoor;
			bottom.position.y += layout.battleDoor.size.y + offset;
			ui.battleDoors[1].Apply(bottom);

			ui.battleDoors[0].Draw();
			ui.battleDoors[1].Draw();
		}
	}

	Sprite::PostDraw();
}
