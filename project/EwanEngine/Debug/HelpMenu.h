#pragma once
#include <string>
#include <vector>

namespace EwanEngine::HelpMenu {

	/// <summary>
	/// メニューバーの **Help**（Debug だけ）。ゲームの作り方の手引き（docs/guide/html/）の章を選ぶと、ブラウザで開く。
	/// </summary>
	/// <remarks>
	/// 章の並びは `docs/guide/html/toc.json`（`node project/tools/guide/build.mjs` が Markdown から作る）を、メニューを開いた瞬間に読む。
	/// 章を足すと、エンジンを作り直さなくてもメニューに出る。Application がメニューバーの最後に呼ぶ。
	/// </remarks>
	void Draw();

	/// <summary>手引きの章の名前（toc.json を読む。Debug 以外と、HTML が無ければ空）。コマンドパレットが使う</summary>
	std::vector<std::string> ChapterTitles();
	/// <summary>名前の章をブラウザで開く。無ければ false</summary>
	bool OpenChapter(const std::string& title);
}
