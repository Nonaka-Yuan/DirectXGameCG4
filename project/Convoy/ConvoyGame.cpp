#include "ConvoyGame.h"
#include "InputDevice.h"
#include "Scene/FadeTransition.h"
#include "Scene/MainScene.h"
#include "Scene/TitleScene.h"

void ConvoyGame::Initialize() {
	fonts_.Load();
	auto fade = [] { return std::make_unique<FadeTransition>(); };
	scenes_.Register("Title", [this] { return std::make_unique<TitleScene>(fonts_); }, fade);
	scenes_.Register("Main", [this] { return std::make_unique<MainScene>(fonts_); }, fade);
	scenes_.Start("Title");
}

void ConvoyGame::Update() {
	// 操作の案内の表記（キーボードかパッドか）はシーンをまたいで覚えておく
	InputDevice::Update();
	scenes_.Update();
}

void ConvoyGame::Finalize() {
	scenes_.Clear();
	fonts_ = GameFonts{};
}
