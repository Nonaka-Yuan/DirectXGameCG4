#include "ControlGuide.h"
#include "InputDevice.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	// --- 置き場所（描画先のピクセル。1920x1080 を基準に、画面の右上） ---
	/// <summary>画面の右端・上端からの余白</summary>
	constexpr Vector2 kMargin = { 40.0f, 32.0f };
	/// <summary>1行の高さ</summary>
	constexpr float kRowHeight = 56.0f;
	/// <summary>「何をするか」の欄の幅。ボタンはこの欄の左に右揃えで並ぶ</summary>
	constexpr float kActionWidth = 150.0f;
	/// <summary>ボタンと「何をするか」の間</summary>
	constexpr float kGap = 16.0f;
	/// <summary>キーの四角の高さ・最小の幅・文字の左右の余白・枠の太さ</summary>
	constexpr float kKeyHeight = 44.0f;
	constexpr float kKeyMinWidth = 44.0f;
	constexpr float kKeyPadding = 12.0f;
	constexpr float kKeyBorder = 3.0f;
	/// <summary>パッドのボタンの丸の半径と、丸を作る三角の数</summary>
	constexpr float kButtonRadius = 23.0f;
	constexpr int kCircleSegments = 24;
	/// <summary>後ろの暗い板の、中身からのはみ出し</summary>
	constexpr float kPanelPadding = 14.0f;

	constexpr Vector4 kPanelColor = { 0.0f, 0.0f, 0.0f, 0.35f };
	constexpr Vector4 kKeyBorderColor = { 0.9f, 0.92f, 0.95f, 0.9f };
	constexpr Vector4 kKeyFillColor = { 0.08f, 0.09f, 0.12f, 0.85f };
	constexpr Vector4 kKeyTextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	constexpr Vector4 kButtonTextColor = { 0.05f, 0.05f, 0.08f, 1.0f };
	constexpr Vector4 kActionTextColor = { 1.0f, 1.0f, 1.0f, 0.95f };
	constexpr Vector4 kShadowColor = { 0.0f, 0.0f, 0.0f, 0.6f };
}

// パッドのボタンの色は Xbox のコントローラーと同じ
const std::array<ControlGuide::Row, ControlGuide::kRowCount> ControlGuide::kRows = { {
	{ "J", "X", { 0.25f, 0.5f, 1.0f, 1.0f }, "攻撃" },
	{ "W", "A", { 0.35f, 0.8f, 0.3f, 1.0f }, "ジャンプ" },
	{ "SPACE", "Y", { 0.95f, 0.8f, 0.2f, 1.0f }, "変形" },
} };

void ControlGuide::Initialize(GameFonts& fonts) {
	for (int i = 0; i < kRowCount; ++i) {
		badgeTexts_[i].SetFont(fonts.caption.get());
		badgeTexts_[i].SetAnchor({ 0.5f, 0.5f });
		actionTexts_[i].SetFont(fonts.caption.get());
		actionTexts_[i].SetText(kRows[i].action);
		actionTexts_[i].SetAnchor({ 0.0f, 0.5f });
		actionTexts_[i].SetColor(kActionTextColor);
		actionTexts_[i].SetShadow({ 2.0f, 3.0f }, kShadowColor);
	}
}

void ControlGuide::QueueCircle(ShapeDrawer& shapes, const Vector2& center, float radius, const Vector4& color) {
	// 真ん中から外周の2点へ、つぶれた四角（三角）を並べる
	for (int i = 0; i < kCircleSegments; ++i) {
		const float a0 = 2.0f * std::numbers::pi_v<float> * i / kCircleSegments;
		const float a1 = 2.0f * std::numbers::pi_v<float> * (i + 1) / kCircleSegments;
		const Vector2 p0 = { center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius };
		const Vector2 p1 = { center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius };
		shapes.DrawQuad({ center, p0, p1, center }, color);
	}
}

void ControlGuide::Queue(ShapeDrawer& shapes) {
	const float screenWidth = static_cast<float>(GraphicsDevice::GetInstance()->GetWidth());
	const float actionLeft = screenWidth - kMargin.x - kActionWidth;
	const float badgeRight = actionLeft - kGap;
	const bool isUsingPad = InputDevice::IsUsingPad();

	// 先に字を置いて、ボタンの幅を決める（キーの四角は字の幅に合わせる）
	float widest = 0.0f;
	std::array<float, kRowCount> badgeWidths{};
	for (int i = 0; i < kRowCount; ++i) {
		const float centerY = kMargin.y + kRowHeight * (i + 0.5f);
		Text& badge = badgeTexts_[i];
		badge.SetText(isUsingPad ? kRows[i].button : kRows[i].key);
		badge.SetColor(isUsingPad ? kButtonTextColor : kKeyTextColor);
		badge.Update();
		badgeWidths[i] = isUsingPad ? kButtonRadius * 2.0f : (std::max)(kKeyMinWidth, badge.GetSize().x + kKeyPadding * 2.0f);
		widest = (std::max)(widest, badgeWidths[i]);

		actionTexts_[i].SetPosition({ actionLeft, centerY });
		actionTexts_[i].Update();
	}

	// 後ろの暗い板（いちばん幅の広いボタンから右端まで）
	const float panelLeft = badgeRight - widest - kPanelPadding;
	const float panelTop = kMargin.y - kPanelPadding * 0.5f;
	shapes.DrawQuad(Quad::FromRect({ panelLeft, panelTop }, { screenWidth - kMargin.x + kPanelPadding - panelLeft, kRowHeight * kRowCount + kPanelPadding }), kPanelColor);

	for (int i = 0; i < kRowCount; ++i) {
		const float centerY = kMargin.y + kRowHeight * (i + 0.5f);
		const float centerX = badgeRight - badgeWidths[i] * 0.5f;
		if (isUsingPad) {
			QueueCircle(shapes, { centerX, centerY }, kButtonRadius, kRows[i].buttonColor);
		} else {
			// キーの形: 明るい枠の中に暗い四角
			const Vector2 leftTop = { badgeRight - badgeWidths[i], centerY - kKeyHeight * 0.5f };
			shapes.DrawQuad(Quad::FromRect(leftTop, { badgeWidths[i], kKeyHeight }), kKeyBorderColor);
			shapes.DrawQuad(Quad::FromRect({ leftTop.x + kKeyBorder, leftTop.y + kKeyBorder }, { badgeWidths[i] - kKeyBorder * 2.0f, kKeyHeight - kKeyBorder * 2.0f }), kKeyFillColor);
		}
		badgeTexts_[i].SetPosition({ centerX, centerY });
		badgeTexts_[i].Update();
	}
}

void ControlGuide::Draw() {
	for (int i = 0; i < kRowCount; ++i) {
		badgeTexts_[i].Draw();
		actionTexts_[i].Draw();
	}
}
