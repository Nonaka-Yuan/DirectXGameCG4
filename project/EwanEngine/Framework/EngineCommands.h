#pragma once
#include <functional>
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

	/// <summary>
	/// このフレームの AfterFinalImage で1回だけ呼ぶ（GPU を待って絵を読む物を、描画の途中ではなくここで。
	/// 途中で待つとコマンドリストが開き直され、その後の描画の設定が消える）
	/// </summary>
	void RunAfterFinalImage(std::function<void()> fn);

	/// <summary>ImGui を描いた後、PostDraw の前に呼ぶ（screenshot {editor: true} の取り込み）</summary>
	void BeforePresent();

	/// <summary>quit を受けたか（メインループを抜ける）</summary>
	bool QuitRequested();

	/// <summary>今描いているフレームの数（起動してから）</summary>
	int GetRenderedFrames();
}
