#include "FadeTransition.h"

#include <algorithm>

#include "2D/Sprite.h"
#include "Base/AssetPath.h"
#include "Base/GraphicsDevice.h"
#include "Graphics/TextureManager.h"

namespace EwanEngine {

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 長さと色を決める =====
	FadeTransition::FadeTransition(int outFrames, int inFrames, MyMath::Vector4 color)
		: outFrames_((std::max)(outFrames, 0)), inFrames_((std::max)(inFrames, 0)), color_(color) {}

	// ===== 覆いの絵を GPU の後で捨てる =====
	FadeTransition::~FadeTransition() {
		// 最後の覆いをまだ GPU が描いているかもしれない
		GraphicsDevice::GetInstance()->DeferDelete(std::move(sprite_));
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 画面を色で覆う =====
	void FadeTransition::Draw(Stage stage, int frame) {
		// --- 覆う割合を決める ---
		// Out は 0 → 1、In は 1 → 0（In の 0 フレーム目は覆ったまま）
		float cover = 1.0f;
		if (stage == Stage::Out) {
			cover = outFrames_ > 0 ? static_cast<float>(frame) / static_cast<float>(outFrames_) : 1.0f;
		} else {
			cover = inFrames_ > 0 ? 1.0f - static_cast<float>(frame) / static_cast<float>(inFrames_) : 0.0f;
		}
		cover = std::clamp(cover, 0.0f, 1.0f);
		if (cover <= 0.0f) { return; }

		// --- 覆いの絵を用意して描く ---
		if (!sprite_) {
			// エンジンの白（ゲームを片付けても残る）を画面いっぱいに伸ばす
			textureHandle_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			sprite_ = Sprite::Create(textureHandle_, { 0.0f, 0.0f });
		}
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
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
