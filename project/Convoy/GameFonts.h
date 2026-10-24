#pragma once
#include "EwanEngine.h"
#include <memory>

/// <summary>
/// 画面に文字を出すフォント（Noto Sans JP Medium）を大きさ別に持つ。ゲームが1つ持って、シーンへ参照で渡す。
/// </summary>
/// <remarks>
/// 字は作ったときの大きさで描かれるので、出したい大きさごとに分けて作る（拡大するとぼやける）。
/// </remarks>
struct GameFonts {
	/// <summary>タイトルのロゴ</summary>
	std::unique_ptr<EwanEngine::Font> title;
	/// <summary>結果の見出し（STAGE CLEAR / GAME OVER）</summary>
	std::unique_ptr<EwanEngine::Font> heading;
	/// <summary>メニューの項目・結果の数字</summary>
	std::unique_ptr<EwanEngine::Font> menu;
	/// <summary>操作の案内など</summary>
	std::unique_ptr<EwanEngine::Font> caption;

	void Load();
};
