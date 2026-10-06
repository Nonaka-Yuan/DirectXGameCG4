#include "ConvoyGame.h"
#include "Scene/MainScene.h"

void ConvoyGame::Initialize() {
	scenes_.Register("Main", [] { return std::make_unique<MainScene>(); });
	scenes_.Start("Main");
}

void ConvoyGame::Finalize() {
	scenes_.Clear();
}
