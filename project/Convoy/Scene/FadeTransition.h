#pragma once
#include "EwanEngine.h"
#include <memory>

/// <summary>
/// 黒く暗転してから明ける、シーンの切り替え。
/// </summary>
class FadeTransition : public EwanEngine::ISceneTransition {
public:
	/// <param name="frames">暗くする・明るくするそれぞれの長さ（フレーム）</param>
	explicit FadeTransition(int frames = 30);

	int GetFrames(Stage stage) const override { (void)stage; return frames_; }
	void Draw(Stage stage, int frame) override;

private:
	int frames_;
	uint32_t whiteTexture_ = 0;
	std::unique_ptr<EwanEngine::Sprite> curtain_;
};
