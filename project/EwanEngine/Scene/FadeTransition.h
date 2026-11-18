#pragma once
#include <memory>

#include "ISceneTransition.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	class Sprite;

	/// <summary>
	/// 暗転の遷移。画面全体を色で覆い（Out）、覆い切ったら次のシーンを読み、明ける（In）。
	/// </summary>
	/// <remarks>
	/// 長さはフレーム（1/60 秒）。読み込みに時間がかかっても、覆っている間に済むので見えない。
	/// 覆いの絵（エンジンの白 1x1 を伸ばした Sprite）は、最後に GPU が使い終わってから捨てる（DeferDelete）。
	/// </remarks>
	class FadeTransition : public ISceneTransition {
	public:
		explicit FadeTransition(int outFrames = 12, int inFrames = 12, MyMath::Vector4 color = { 0.0f, 0.0f, 0.0f, 1.0f });
		~FadeTransition() override;

		int GetFrames(Stage stage) const override { return stage == Stage::Out ? outFrames_ : inFrames_; }
		void Draw(Stage stage, int frame) override;

	private:
		int outFrames_;
		int inFrames_;
		MyMath::Vector4 color_;
		std::unique_ptr<Sprite> sprite_;
		uint32_t textureHandle_ = 0;
	};
}
