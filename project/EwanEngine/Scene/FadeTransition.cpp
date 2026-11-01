#include "FadeTransition.h"
#include "2D/Sprite.h"
#include "Base/AssetPath.h"
#include "Base/DirectXCommon.h"
#include "Graphics/TextureManager.h"
#include <algorithm>

namespace EwanEngine {

	FadeTransition::FadeTransition(int outFrames, int inFrames, MyMath::Vector4 color)
		: outFrames_((std::max)(outFrames, 0)), inFrames_((std::max)(inFrames, 0)), color_(color) {}

	FadeTransition::~FadeTransition() {
		// 最後の覆いをまだ GPU が描いているかもしれない
		DirectXCommon::GetInstance()->DeferDelete(std::move(sprite_));
	}

	void FadeTransition::Draw(Stage stage, int frame) {
		// Out は 0 → 1、In は 1 → 0（In の 0 フレーム目は覆ったまま）
		float cover = 1.0f;
		if (stage == Stage::Out) {
			cover = outFrames_ > 0 ? static_cast<float>(frame) / static_cast<float>(outFrames_) : 1.0f;
		} else {
			cover = inFrames_ > 0 ? 1.0f - static_cast<float>(frame) / static_cast<float>(inFrames_) : 0.0f;
		}
		cover = std::clamp(cover, 0.0f, 1.0f);
		if (cover <= 0.0f) { return; }

		if (!sprite_) {
			// エンジンの白（ゲームを片付けても残る）を画面いっぱいに伸ばす
			textureHandle_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			sprite_ = Sprite::Create(textureHandle_, { 0.0f, 0.0f });
		}
		DirectXCommon* dx = DirectXCommon::GetInstance();
		sprite_->SetAnchorPoint({ 0.0f, 0.0f });
		sprite_->SetPosition({ 0.0f, 0.0f });
		sprite_->SetSize({ static_cast<float>(dx->GetWidth()), static_cast<float>(dx->GetHeight()) });
		sprite_->SetColor(MyMath::Vector4{ color_.x, color_.y, color_.z, color_.w * cover });
		sprite_->Update();
		Sprite::PreDraw();
		sprite_->Draw(textureHandle_);
		Sprite::PostDraw();
	}
}
