#pragma once
#include <string>

namespace EwanEngine::EngineCommands {

	/// <summary>
	/// エンジンの分の命令を窓口に載せます（ping / stats / log.tail / problems / screenshot / frame.wait / quit）。
	/// シーンの分（scene.* / entity.* / input.*）は EcsScene が載せます。一覧は docs/design/remote_console.md
	/// </summary>
	void RegisterAll(const std::wstring& gameTitle);
	void UnregisterAll();

	/// <summary>フレームの頭で呼ぶ（frame.wait の数え）</summary>
	void BeginFrame();

	/// <summary>ポストエフェクトの描画の後、画面へ写す前に呼ぶ（screenshot の取り込み）</summary>
	void AfterFinalImage();

	/// <summary>ImGui を描いた後、PostDraw の前に呼ぶ（screenshot {editor: true} の取り込み）</summary>
	void BeforePresent();

	/// <summary>quit を受けたか（メインループを抜ける）</summary>
	bool QuitRequested();

	/// <summary>今描いているフレームの数（起動してから）</summary>
	int GetRenderedFrames();
}
