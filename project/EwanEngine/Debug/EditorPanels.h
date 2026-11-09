#pragma once
#include <string>
#include <vector>

namespace EwanEngine::EditorPanels {

	/// <summary>
	/// エディタのパネル（Hierarchy・Inspector・Engine など）を開く・閉じる表（Debug だけ）。
	/// </summary>
	/// <remarks>
	/// - パネルを描く所は `ImGui::Begin(name)` の代わりに `EditorPanels::Begin(name)` を呼ぶ。閉じていれば false を返し、
	///   ImGui の窓を作らない（**false のときは `ImGui::End()` を呼ばない**）。true なら今までどおり `ImGui::End()` で閉じる。
	/// - 初めて `Begin` を呼んだときに表に載る（閉じていても毎フレーム呼ぶので、閉じたパネルも表に残る）。
	///   メニューの Window とコマンドパレットは、この表から並べる。
	/// - 開いているかは imgui.ini の `[EwanPanels][Open]` に覚える（窓の並びと同じファイル。次に起動しても閉じたまま）。
	/// - Release（ImGui 無し）では、どれも何もしない。
	/// </remarks>

	/// <summary>
	/// パネルを始める。閉じていれば false（ImGui の窓は作らない）。
	/// `closable` が false なら ✕ を出さない（Game）。`contentVisible` には ImGui::Begin の答え（タブの裏・畳まれていれば false）を入れる。
	/// </summary>
	bool Begin(const char* name, int imguiWindowFlags = 0, bool closable = true, bool* contentVisible = nullptr);

	/// <summary>開いて前に出す（次にそのパネルを描くとき）。まだ表に無い名前でもよい</summary>
	void Open(const std::string& name);
	void Close(const std::string& name);
	bool IsOpen(const std::string& name);

	struct Info {
		std::string name;
		bool open = true;
		bool closable = true;
	};
	/// <summary>表に載っているパネル（初めて描いた順）</summary>
	std::vector<Info> List();

	/// <summary>imgui.ini に開いているかを覚える読み書き手を足す（ImGui を作った直後、最初の NewFrame より前に）</summary>
	void InstallSettingsHandler();

	/// <summary>メニューバーの **Window**（パネルの出し入れ・配置のテンプレ・コマンドパレット）</summary>
	void DrawWindowMenu();

	// ---- 配置のテンプレ（エンジンに1つ: project/EwanEngine/resources/templates/editor_layout.ini） ----
	// 中身は imgui.ini から、窓の位置・大きさ・ドッキングと、パネルを開いているか（[EwanPanels]）だけを取った物。
	// 文字の大きさ（[EwanEditor]）は入れない（好みなので、配置を戻しても変えない）。

	/// <summary>テンプレのファイルがあるか</summary>
	bool HasLayoutTemplate();
	/// <summary>今の配置をテンプレに書く（次のフレームの頭）</summary>
	void RequestSaveLayoutTemplate();
	/// <summary>テンプレの配置に戻す（次のフレームの頭）</summary>
	void RequestRestoreLayoutTemplate();
	/// <summary>Application がフレームの間（ImGui の NewFrame の前）に呼ぶ。頼まれた保存・戻すをここでする。失敗は error に</summary>
	void ApplyLayoutRequests(std::string* error = nullptr);
	/// <summary>起動時、imgui.ini が無いときに最初の NewFrame の前に呼ぶ。テンプレを読めたら true</summary>
	bool LoadLayoutTemplateNow();
	/// <summary>テンプレの場所</summary>
	std::string LayoutTemplatePath();
}
