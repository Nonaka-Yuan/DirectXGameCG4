#include "FadeTransition.h"
#include <algorithm>

using namespace EwanEngine;

FadeTransition::FadeTransition(int frames) : frames_((std::max)(1, frames)) {
	whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
	curtain_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
	// Sprite の基準点は既定で中心。左上 (0, 0) から画面全体を覆うように
	curtain_->SetAnchorPoint({ 0.0f, 0.0f });
}

void FadeTransition::Draw(Stage stage, int frame) {
	const float rate = std::clamp(static_cast<float>(frame) / static_cast<float>(frames_), 0.0f, 1.0f);
	const float alpha = stage == Stage::Out ? rate : 1.0f - rate;

	GraphicsDevice* dx = GraphicsDevice::GetInstance();
	curtain_->SetSize({ static_cast<float>(dx->GetWidth()), static_cast<float>(dx->GetHeight()) });
	curtain_->SetColor({ 0.0f, 0.0f, 0.0f, alpha });
	curtain_->Update();

	Sprite::PreDraw();
	curtain_->Draw(whiteTexture_);
	Sprite::PostDraw();
}
