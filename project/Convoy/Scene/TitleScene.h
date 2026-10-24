#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>
#include <vector>
#include "../GameFonts.h"
#include "Menu.h"

/// <summary>
/// タイトル画面。右にプレイヤーの機体を回して見せ、左にロゴとメニュー（スタート・おわる）を出す。
/// </summary>
class TitleScene : public EwanEngine::IScene {
public:
	explicit TitleScene(GameFonts& fonts) : fonts_(fonts) {}

	void Initialize() override;
	void Finalize() override;
	void Update() override;
	void Draw() override;

	const char* GetDebugName() const override { return "Title"; }

private:
	/// <summary>機体を今の角度に置いて、姿勢を作る</summary>
	void UpdateModel();

	GameFonts& fonts_;

	EwanEngine::Camera camera_;
	/// <summary>3Dモデルを描くシーンには必ず1つ要る（MainScene と同じ）</summary>
	std::unique_ptr<EwanEngine::DirectionalLight> directionalLight_;
	std::unique_ptr<EwanEngine::Skybox> skybox_;

	/// <summary>回して見せる機体</summary>
	std::unique_ptr<EwanEngine::Model> model_;
	EwanEngine::WorldTransform modelTransform_;
	float modelYaw_ = 0.0f;

	/// <summary>機体の足元の台（ステージのブロック）</summary>
	std::unique_ptr<EwanEngine::Model> blockModel_;
	std::array<EwanEngine::WorldTransform, 3> blockTransforms_;

	EwanEngine::Text logo_;
	EwanEngine::Text hint_;
	Menu menu_;

	/// <summary>ロゴの下の線と、左側の文字を読みやすくする暗い帯</summary>
	uint32_t whiteTexture_ = 0;
	std::unique_ptr<EwanEngine::Sprite> logoLine_;
	/// <summary>0 番が濃いところ、残りが端の薄くなっていく帯</summary>
	std::vector<std::unique_ptr<EwanEngine::Sprite>> shades_;
	static constexpr int kShadeSteps = 16;

	/// <summary>決定したら、暗転が終わるまでもう受けない</summary>
	bool hasDecided_ = false;
};
