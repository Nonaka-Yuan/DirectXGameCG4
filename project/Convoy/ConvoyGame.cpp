#include "ConvoyGame.h"
#include "InputDevice.h"
#include "Sound/SoundPlayer.h"
#include "Scene/FadeTransition.h"
#include "Scene/MainScene.h"
#include "Scene/TitleScene.h"

void ConvoyGame::Initialize() {
	fonts_.Load();
	// 音は先に全部読んでおく（鳴らす瞬間に読むと引っかかる）
	SoundPlayer::GetInstance()->Initialize();
	auto fade = [] { return std::make_unique<FadeTransition>(); };
	scenes_.Register("Title", [this] { return std::make_unique<TitleScene>(fonts_); }, fade);
	scenes_.Register("Main", [this] { return std::make_unique<MainScene>(fonts_); }, fade);
	scenes_.Start("Title");
}

void ConvoyGame::Update() {
	// 操作の案内の表記（キーボードかパッドか）はシーンをまたいで覚えておく
	InputDevice::Update();
	SoundPlayer::GetInstance()->Update();
	scenes_.Update();
}

void ConvoyGame::DrawImGui() {
	scenes_.DrawImGui();
	// 音量の調整（Debug のみ。Release では何もしない）
	SoundPlayer::GetInstance()->DrawImGui();
}

void ConvoyGame::Finalize() {
	scenes_.Clear();
	// 鳴っている音を止めてから音のデータを手放す（シーンを片付けた後）
	SoundPlayer::GetInstance()->Finalize();
	fonts_ = GameFonts{};
}
