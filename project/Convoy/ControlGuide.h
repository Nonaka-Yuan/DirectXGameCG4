#pragma once
#include "EwanEngine.h"
#include <array>
#include "GameFonts.h"

/// <summary>
/// 画面右上の操作の案内（攻撃・ジャンプ・変形のボタン）。最後に触ったのがキーボードかパッドか（InputDevice）で表記を切り替える。
/// </summary>
/// <remarks>
/// キーボードはキーの形の四角（J / W / SPACE）、パッドはボタンの色の丸（X 青 / A 緑 / Y 黄）。
/// 四角と丸は ShapeDrawer に積み、文字は Text で描く。Queue してから、Sprite::PreDraw と PostDraw の間で
/// ShapeDrawer の描画の後に Draw を呼ぶ。
/// </remarks>
class ControlGuide {
public:
	void Initialize(GameFonts& fonts);

	/// <summary>四角・丸を shapes に積み、文字を並べる</summary>
	void Queue(EwanEngine::ShapeDrawer& shapes);

	void Draw();

private:
	struct Row {
		/// <summary>キーボードのキーの表記</summary>
		const char* key;
		/// <summary>パッドのボタンの表記と色</summary>
		const char* button;
		MyMath::Vector4 buttonColor;
		/// <summary>何をするか</summary>
		const char* action;
	};
	static constexpr int kRowCount = 3;
	static const std::array<Row, kRowCount> kRows;

	/// <summary>中心 center・半径 radius の丸を、細い三角の扇で積む</summary>
	static void QueueCircle(EwanEngine::ShapeDrawer& shapes, const MyMath::Vector2& center, float radius, const MyMath::Vector4& color);

	std::array<EwanEngine::Text, kRowCount> badgeTexts_;
	std::array<EwanEngine::Text, kRowCount> actionTexts_;
};
