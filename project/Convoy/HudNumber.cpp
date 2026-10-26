#include "HudNumber.h"
#include <algorithm>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>数字の絵の大きさ（ピクセル）</summary>
	constexpr Vector2 kSheetSize = { 720.0f, 200.0f };

	/// <summary>
	/// 0〜9 のコマ（x, y, 幅, 高さ。ピクセル）。ThrustLimit の resources/BattleHud/layout.json の digitCells と同じ。
	/// 字ごとに幅が違う（1 が細い）ので、等分割せずにコマで持つ
	/// </summary>
	struct Cell {
		float x, y, width, height;
	};
	constexpr Cell kCells[10] = {
		{ 10.0f, 20.0f, 62.0f, 162.0f },
		{ 82.0f, 20.0f, 39.0f, 162.0f },
		{ 136.0f, 20.0f, 63.0f, 162.0f },
		{ 212.0f, 20.0f, 63.0f, 162.0f },
		{ 284.0f, 20.0f, 68.0f, 162.0f },
		{ 362.0f, 20.0f, 61.0f, 162.0f },
		{ 435.0f, 20.0f, 61.0f, 162.0f },
		{ 505.0f, 20.0f, 59.0f, 162.0f },
		{ 572.0f, 20.0f, 62.0f, 162.0f },
		{ 645.0f, 20.0f, 61.0f, 162.0f },
	};

	/// <summary>字間（字の高さに対する比）</summary>
	constexpr float kSpacing = 0.1f;
}

void HudNumber::Initialize(const std::string& sheetPath) {
	texture_ = TextureManager::GetInstance()->Load(sheetPath);
	for (auto& sprite : sprites_) {
		sprite = Sprite::Create(texture_, { 0.0f, 0.0f });
		// Sprite の基準点は既定で中心。位置を字の左上として扱う
		sprite->SetAnchorPoint({ 0.0f, 0.0f });
	}
	count_ = 0;
}

float HudNumber::DigitWidth(int digit, float height) const {
	const Cell& cell = kCells[digit];
	return height * cell.width / cell.height;
}

float HudNumber::Set(int value, const Vector2& rightTop, float height, const Vector4& color) {
	// 下の桁から取り出す（0 も1桁として出す）
	int digits[kMaxDigits];
	int count = 0;
	value = (std::max)(0, value);
	do {
		digits[count++] = value % 10;
		value /= 10;
	} while (value > 0 && count < kMaxDigits);

	// 右端から左へ置いていく
	float x = rightTop.x;
	for (int i = 0; i < count; ++i) {
		const int digit = digits[i];
		const float width = DigitWidth(digit, height);
		x -= width;
		const Cell& cell = kCells[digit];
		Sprite* sprite = sprites_[i].get();
		sprite->SetPosition({ x, rightTop.y });
		sprite->SetSize({ width, height });
		sprite->SetColor(color);
		sprite->SetTexBase({ cell.x / kSheetSize.x, cell.y / kSheetSize.y });
		sprite->SetTexSize({ cell.width / kSheetSize.x, cell.height / kSheetSize.y });
		sprite->Update();
		x -= height * kSpacing;
	}
	count_ = count;
	// 最後に足した字間の分を戻して、左端を返す
	return x + height * kSpacing;
}

float HudNumber::Measure(int value, float height) const {
	value = (std::max)(0, value);
	float width = 0.0f;
	int count = 0;
	do {
		width += DigitWidth(value % 10, height);
		value /= 10;
		++count;
	} while (value > 0 && count < kMaxDigits);
	return width + height * kSpacing * (count - 1);
}

void HudNumber::Draw() {
	for (int i = 0; i < count_; ++i) {
		sprites_[i]->Draw(texture_);
	}
}
