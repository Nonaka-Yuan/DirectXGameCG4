#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>
#include <string>

/// <summary>
/// 数字を画面に出す（ThrustLimit の数字の絵 resources/hud/numbers.png を1字ずつ切り出して並べる）。
/// </summary>
/// <remarks>
/// Set で並べてから、Sprite::PreDraw と PostDraw の間で Draw を呼ぶ。座標は描画先のピクセル。
/// 絵は白なので、色はそのまま掛かる。
/// </remarks>
class HudNumber {
public:
	void Initialize(const std::string& sheetPath);

	/// <summary>value を右揃えで並べる。height は字の高さ（ピクセル）。並べた左端の x を返す</summary>
	float Set(int value, const MyMath::Vector2& rightTop, float height, const MyMath::Vector4& color);

	/// <summary>value を height の高さで並べたときの幅（左揃えで置きたいときに、右端を出すのに使う）</summary>
	float Measure(int value, float height) const;

	/// <summary>何も出さない</summary>
	void Hide() { count_ = 0; }

	void Draw();

private:
	/// <summary>出せる桁数の上限</summary>
	static constexpr int kMaxDigits = 4;

	/// <summary>字の幅（その数字のコマの縦横比から）</summary>
	float DigitWidth(int digit, float height) const;

	uint32_t texture_ = 0;
	std::array<std::unique_ptr<EwanEngine::Sprite>, kMaxDigits> sprites_;
	int count_ = 0;
};
