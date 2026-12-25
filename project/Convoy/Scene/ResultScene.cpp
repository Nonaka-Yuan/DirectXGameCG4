#include "ResultScene.h"
#include "FadeTransition.h"
#include "MainScene.h"
#include "TitleScene.h"
#include <algorithm>
#include <cstdio>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr Vector4 kClearColor = { 1.0f, 0.86f, 0.25f, 1.0f };
	constexpr Vector4 kGameOverColor = { 1.0f, 0.3f, 0.25f, 1.0f };
	/// <summary>後ろのゲームをどれだけ暗くするか</summary>
	constexpr float kShadeAlpha = 0.6f;

	// --- 置き場所（描画先のピクセル。1920x1080 を基準に、横は真ん中） ---
	constexpr float kHeadingY = 360.0f;
	constexpr float kHeadingLetterSpacing = 10.0f;
	/// <summary>見出しの上下の線の、見出しの中心からの距離・太さ</summary>
	constexpr float kLineOffset = 110.0f;
	constexpr float kLineThickness = 6.0f;
	constexpr float kStatsY = 540.0f;
	/// <summary>メニューの1つめの位置。クリアのときはレベルと時間の分だけ下げる</summary>
	constexpr float kMenuYClear = 720.0f;
	constexpr float kMenuYGameOver = 600.0f;
	constexpr float kMenuSpacing = 100.0f;

	// --- 出てくる流れ（フレーム） ---
	/// <summary>暗くなりきるまで</summary>
	constexpr int kShadeInFrames = 30;
	/// <summary>見出しが縮みながら出る</summary>
	constexpr int kHeadingDelayFrames = 10;
	constexpr int kHeadingInFrames = 25;
	/// <summary>メニューが出始めるまで・出きるまで</summary>
	constexpr int kMenuDelayFrames = 40;
	constexpr int kMenuInFrames = 20;

	float EaseOutCubic(float t) {
		t = std::clamp(t, 0.0f, 1.0f);
		const float inv = 1.0f - t;
		return 1.0f - inv * inv * inv;
	}

	/// <summary>フレーム数を「分:秒.百分の一秒」にする</summary>
	std::string FormatTime(int frames) {
		const int centiseconds = frames * 100 / 60;
		char buffer[32];
		std::snprintf(buffer, sizeof(buffer), "%02d:%02d.%02d", centiseconds / 6000, centiseconds / 100 % 60, centiseconds % 100);
		return buffer;
	}
}

void ResultScene::Initialize() {
	const bool isClear = info_.kind == Kind::kClear;
	const float centerX = static_cast<float>(GraphicsDevice::GetInstance()->GetWidth()) * 0.5f;

	heading_.SetFont(fonts_.heading.get());
	heading_.SetText(isClear ? "STAGE CLEAR" : "GAME OVER");
	heading_.SetAnchor({ 0.5f, 0.5f });
	heading_.SetLetterSpacing(kHeadingLetterSpacing);
	heading_.SetShadow({ 5.0f, 7.0f }, { 0.0f, 0.0f, 0.0f, 0.6f });

	stats_.SetFont(fonts_.menu.get());
	stats_.SetText("レベル  " + std::to_string(info_.level) + "　　タイム  " + FormatTime(info_.playFrames));
	stats_.SetAnchor({ 0.5f, 0.5f });
	stats_.SetPosition({ centerX, kStatsY });
	stats_.SetShadow({ 3.0f, 4.0f }, { 0.0f, 0.0f, 0.0f, 0.6f });

	if (isClear) {
		menu_.Initialize(fonts_.menu.get(), { "タイトルへ" }, { centerX, kMenuYClear }, kMenuSpacing);
	} else {
		menu_.Initialize(fonts_.menu.get(), { "リトライ", "タイトルへ" }, { centerX, kMenuYGameOver }, kMenuSpacing);
	}

	whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
	shade_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
	shade_->SetAnchorPoint({ 0.0f, 0.0f });
	lineTop_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
	lineBottom_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
	hasDecided_ = false;
}

void ResultScene::Update() {
	const bool acceptsInput = !hasDecided_ && !Scenes().IsTransitioning() && GetFrame() >= kMenuDelayFrames + kMenuInFrames;
	const int decided = menu_.Update(acceptsInput);
	if (decided < 0) {
		return;
	}
	hasDecided_ = true;

	// ゲームオーバーの 0 番だけがリトライ。ほかはタイトルへ
	if (info_.kind == Kind::kGameOver && decided == 0) {
		MainScene::Start start;
		start.stagePath = info_.retryStage;
		start.level = info_.retryLevel;
		start.playFrames = info_.playFrames;
		Scenes().Change(std::make_unique<MainScene>(fonts_, start), std::make_unique<FadeTransition>());
	} else {
		Scenes().Change(std::make_unique<TitleScene>(fonts_), std::make_unique<FadeTransition>());
	}
}

void ResultScene::Draw() {
	GraphicsDevice* dx = GraphicsDevice::GetInstance();
	const float screenWidth = static_cast<float>(dx->GetWidth());
	const float screenHeight = static_cast<float>(dx->GetHeight());
	const float centerX = screenWidth * 0.5f;
	const float frame = static_cast<float>(GetFrame());
	const bool isClear = info_.kind == Kind::kClear;
	const Vector4 accent = isClear ? kClearColor : kGameOverColor;

	// 後ろのゲームを暗くする
	const float shadeIn = EaseOutCubic(frame / kShadeInFrames);
	shade_->SetPosition({ 0.0f, 0.0f });
	shade_->SetSize({ screenWidth, screenHeight });
	shade_->SetColor({ 0.0f, 0.0f, 0.0f, kShadeAlpha * shadeIn });
	shade_->Update();

	// 見出しは大きいところから縮みながら出る
	const float headingIn = EaseOutCubic((frame - kHeadingDelayFrames) / kHeadingInFrames);
	heading_.SetPosition({ centerX, kHeadingY });
	heading_.SetScale(1.0f + 0.5f * (1.0f - headingIn));
	heading_.SetColor({ accent.x, accent.y, accent.z, headingIn });
	heading_.Update();

	// 上下の線は最初から伸びきった長さ（見出しが縮みきったときの幅に合わせる）。濃さだけ見出しと一緒に上げる
	const float lineWidth = heading_.GetSize().x / heading_.GetScale() + 160.0f;
	for (Sprite* line : { lineTop_.get(), lineBottom_.get() }) {
		line->SetSize({ lineWidth, kLineThickness });
		line->SetColor({ accent.x, accent.y, accent.z, 0.8f * headingIn });
	}
	lineTop_->SetPosition({ centerX, kHeadingY - kLineOffset });
	lineBottom_->SetPosition({ centerX, kHeadingY + kLineOffset });
	lineTop_->Update();
	lineBottom_->Update();

	const float menuIn = EaseOutCubic((frame - kMenuDelayFrames) / kMenuInFrames);
	menu_.SetAlpha(menuIn);
	if (isClear) {
		stats_.SetColor({ 1.0f, 1.0f, 1.0f, menuIn });
		stats_.Update();
	}

	Sprite::PreDraw();
	shade_->Draw(whiteTexture_);
	lineTop_->Draw(whiteTexture_);
	lineBottom_->Draw(whiteTexture_);
	heading_.Draw();
	if (isClear) {
		stats_.Draw();
	}
	menu_.Draw();
	Sprite::PostDraw();
}
