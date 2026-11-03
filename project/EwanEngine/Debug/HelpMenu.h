#pragma once

namespace EwanEngine::HelpMenu {

	/// <summary>
	/// メニューバーの **Help**（Debug だけ）。ゲームの作り方の手引き（docs/guide/html/）の章を選ぶと、ブラウザで開く。
	/// </summary>
	/// <remarks>
	/// 章の並びは `docs/guide/html/toc.json`（`node project/tools/guide/build.mjs` が Markdown から作る）を、メニューを開いた瞬間に読む。
	/// 章を足すと、エンジンを作り直さなくてもメニューに出る。Application がメニューバーの最後に呼ぶ。
	/// </remarks>
	void Draw();
}
