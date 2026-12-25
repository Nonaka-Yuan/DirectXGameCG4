#include "TitleScene.h"
#include "FadeTransition.h"
#include "MainScene.h"
#include "../InputDevice.h"
#include "Sound/SoundPlayer.h"
#include "../Stage.h"
#include <algorithm>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr const char* kModelName = "convoy";
	constexpr const char* kAnimationDirectory = "resources/convoy";
	constexpr const char* kAnimationFile = "convoy.glb";
	constexpr const char* kIdleClip = "Robot_Idle";
	/// <summary>機体の大きさと足元の高さ（Player と同じ）</summary>
	constexpr float kModelScale = 0.87f;
	constexpr float kModelFootOffset = 0.45f;
	/// <summary>機体の足元の位置（ワールド）と、1フレームに回す角度</summary>
	constexpr Vector3 kModelFeet = { 2.3f, -1.1f, 0.0f };
	constexpr float kModelTurnSpeed = 0.008f;
	/// <summary>ステージのブロック1つの大きさ</summary>
	constexpr float kTileSize = 2.0f;

	// --- 文字の置き場所（描画先のピクセル。1920x1080 を基準） ---
	constexpr float kLeft = 250.0f;
	constexpr float kLogoY = 330.0f;
	constexpr float kLogoLetterSpacing = 18.0f;
	constexpr Vector2 kMenuCenter = { 470.0f, 640.0f };
	constexpr float kMenuSpacing = 100.0f;
	constexpr float kHintY = 1000.0f;
	/// <summary>決定の案内。最後に触ったのがキーボードかパッドかで切り替える</summary>
	constexpr const char* kHintKeyboard = "Space　決定";
	constexpr const char* kHintPad = "A　決定";
	constexpr Vector4 kAccentColor = { 0.3f, 0.85f, 1.0f, 1.0f };
	/// <summary>左側の暗い帯。濃いところの幅（画面の幅に対する比）・濃さと、そこから薄くなっていく幅（ピクセル）</summary>
	constexpr float kShadeWidthRate = 0.4f;
	constexpr float kShadeAlpha = 0.4f;
	constexpr float kShadeFadeWidth = 240.0f;
	constexpr Vector3 kShadeColor = { 0.0f, 0.02f, 0.08f };

	/// <summary>ロゴが出てくる長さと、メニューが出始めるまで（フレーム）</summary>
	constexpr int kLogoInFrames = 40;
	constexpr int kMenuDelayFrames = 25;
	constexpr int kMenuInFrames = 25;

	float EaseOutCubic(float t) {
		t = std::clamp(t, 0.0f, 1.0f);
		const float inv = 1.0f - t;
		return 1.0f - inv * inv * inv;
	}
}

void TitleScene::Initialize() {
	camera_.Initialize();
	camera_.translation_ = { 0.0f, 0.4f, -7.5f };
	camera_.UpdateMatrix();
	camera_.TransferMatrix();

	directionalLight_ = std::make_unique<DirectionalLight>();
	directionalLight_->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
	directionalLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
	directionalLight_->data->direction = { 0.3f, -1.0f, 0.5f };
	directionalLight_->data->intensity = 1.0f;
	Model::SetDefaultDirectionalLight(directionalLight_.get());

	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(Stage::kDefaultSkybox);

	model_ = Model::CreateFromGLTF(kModelName);
	model_->PlayAnimation(kAnimationDirectory, kAnimationFile, kIdleClip, Model::AnimationPlayback::Loop);
	modelTransform_.Initialize();
	// 斜め前から見える向きで始める
	modelYaw_ = -std::numbers::pi_v<float> * 0.25f;
	// 最初のフレームから姿勢（スキニング）を作っておく。作る前に描くと形が崩れる
	UpdateModel();

	blockModel_ = Model::CreateFromOBJ("block");
	for (size_t i = 0; i < blockTransforms_.size(); ++i) {
		WorldTransform& transform = blockTransforms_[i];
		transform.Initialize();
		const float half = kTileSize * 0.5f;
		transform.scale_ = { half, half, half };
		transform.translation_ = { kModelFeet.x + (static_cast<float>(i) - 1.0f) * kTileSize, kModelFeet.y - half, 0.0f };
		transform.UpdateMatrix();
		transform.TransferMatrix();
	}

	logo_.SetFont(fonts_.title.get());
	logo_.SetText("ビーの謎");
	logo_.SetAnchor({ 0.0f, 0.5f });
	logo_.SetLetterSpacing(kLogoLetterSpacing);
	logo_.SetShadow({ 6.0f, 8.0f }, { 0.0f, 0.0f, 0.0f, 0.55f });

	hint_.SetFont(fonts_.caption.get());
	hint_.SetAnchor({ 0.0f, 0.5f });
	hint_.SetPosition({ kLeft + 100.0f, kHintY });
	hint_.SetShadow({ 2.0f, 3.0f }, { 0.0f, 0.0f, 0.0f, 0.6f });

	menu_.Initialize(fonts_.menu.get(), { "スタート", "おわる" }, kMenuCenter, kMenuSpacing);

	whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
	logoLine_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
	logoLine_->SetAnchorPoint({ 0.0f, 0.5f });
	// 帯の端は細い帯を並べて少しずつ薄くする（くっきりした境目が出ないように）
	shades_.clear();
	for (int i = 0; i <= kShadeSteps; ++i) {
		auto shade = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
		shade->SetAnchorPoint({ 0.0f, 0.0f });
		shades_.push_back(std::move(shade));
	}
	hasDecided_ = false;
	SoundPlayer::GetInstance()->PlayBgm("bgm_title");
}

void TitleScene::Finalize() {
	// ライトの実体はこのシーンと一緒に消えるので、既定から外しておく
	Model::SetDefaultDirectionalLight(nullptr);
}

void TitleScene::UpdateModel() {
	modelTransform_.scale_ = { kModelScale, kModelScale, kModelScale };
	modelTransform_.rotation_ = { 0.0f, modelYaw_, 0.0f };
	modelTransform_.translation_ = { kModelFeet.x, kModelFeet.y + kModelFootOffset * kModelScale, kModelFeet.z };
	modelTransform_.UpdateMatrix();
	modelTransform_.TransferMatrix();
	model_->Update(modelTransform_, camera_);
}

void TitleScene::Update() {
	modelYaw_ += kModelTurnSpeed;
	UpdateModel();

	// メニューが出きるまでと、暗転のあいだは受けない
	const bool acceptsInput = !hasDecided_ && !Scenes().IsTransitioning() && GetFrame() >= kMenuDelayFrames + kMenuInFrames;
	switch (menu_.Update(acceptsInput)) {
	case 0:
		hasDecided_ = true;
		Scenes().Change(std::make_unique<MainScene>(fonts_), std::make_unique<FadeTransition>());
		break;
	case 1:
		hasDecided_ = true;
		Scenes().RequestQuit();
		break;
	default:
		break;
	}
}

void TitleScene::Draw() {
	skybox_->Draw(camera_);

	Model::PreDraw();
	for (const WorldTransform& transform : blockTransforms_) {
		blockModel_->Draw(transform, camera_);
	}
	model_->Draw(modelTransform_, camera_);
	Model::PostDraw();

	GraphicsDevice* dx = GraphicsDevice::GetInstance();
	const float screenWidth = static_cast<float>(dx->GetWidth());
	const float screenHeight = static_cast<float>(dx->GetHeight());
	const float frame = static_cast<float>(GetFrame());

	// 左側を少し暗くして、文字を空の上でも読みやすくする
	const float solidWidth = screenWidth * kShadeWidthRate;
	const float stepWidth = kShadeFadeWidth / kShadeSteps;
	shades_[0]->SetPosition({ 0.0f, 0.0f });
	shades_[0]->SetSize({ solidWidth, screenHeight });
	shades_[0]->SetColor({ kShadeColor.x, kShadeColor.y, kShadeColor.z, kShadeAlpha });
	shades_[0]->Update();
	for (int i = 1; i <= kShadeSteps; ++i) {
		const float rate = 1.0f - static_cast<float>(i) / (kShadeSteps + 1);
		shades_[i]->SetPosition({ solidWidth + stepWidth * (i - 1), 0.0f });
		shades_[i]->SetSize({ stepWidth, screenHeight });
		shades_[i]->SetColor({ kShadeColor.x, kShadeColor.y, kShadeColor.z, kShadeAlpha * rate });
		shades_[i]->Update();
	}

	// ロゴは左から滑り込みながら出る
	const float logoIn = EaseOutCubic(frame / kLogoInFrames);
	logo_.SetPosition({ 150.0f - 60.0f * (1.0f - logoIn), kLogoY });
	logo_.SetColor({ 1.0f, 1.0f, 1.0f, logoIn });
	logo_.Update();

	// ロゴの下の線は左から伸びる
	logoLine_->SetPosition({ kLeft - 100.0f, kLogoY + logo_.GetSize().y * 0.42f });
	logoLine_->SetSize({ logo_.GetSize().x * logoIn, 8.0f });
	logoLine_->SetColor(kAccentColor);
	logoLine_->Update();

	const float menuIn = EaseOutCubic((frame - kMenuDelayFrames) / kMenuInFrames);
	menu_.SetAlpha(menuIn);
	hint_.SetText(InputDevice::IsUsingPad() ? kHintPad : kHintKeyboard);
	hint_.SetColor({ 1.0f, 1.0f, 1.0f, 0.75f * menuIn });
	hint_.Update();

	Sprite::PreDraw();
	for (auto& shade : shades_) {
		shade->Draw(whiteTexture_);
	}
	logoLine_->Draw(whiteTexture_);
	logo_.Draw();
	menu_.Draw();
	hint_.Draw();
	Sprite::PostDraw();
}
