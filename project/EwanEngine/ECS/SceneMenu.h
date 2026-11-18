#pragma once
#include <array>
#include <functional>
#include <string>
#include <vector>

#include "SceneCatalog.h"

namespace EwanEngine {

	class SceneFlow;

	/// <summary>
	/// 画面の上のメニューバーの **File** と **Scene**、その窓（保存の確認・新しいシーン・別名で保存・開く）とショートカット（Debug だけ）。
	/// </summary>
	/// <remarks>
	/// - Scene メニュー: 新しいシーン・検索・最近開いたシーン・全部のシーン（resources/scenes/ のフォルダがそのままサブメニュー）。
	///   今のシーンにチェック、起動シーン（game.json）に [start]。右クリックで起動シーンにする。
	/// - **編集中に保存していない変更があれば、別のシーンへ行く前に「保存 / 保存しない / やめる」を聞く。**
	///   再生中は聞かない（再生中の変更は停止で消えるので、保存する物が無い）。再生中に選ぶと再生したまま移る。
	/// - 一覧はメニューを開いた瞬間に読み直す（起動中に作ったシーンもすぐ出る）。
	/// - World を触らない。何をするかは EcsScene が `Context` で渡す。見出し（File / Scene）は英語、中身は日本語。
	/// </remarks>
	class SceneMenu {
	public:
		struct Context {
			std::string currentPath;
			bool dirty = false;
			bool inPlay = false;
			SceneFlow* flow = nullptr;
			/// <summary>保存する。保存できたら true</summary>
			std::function<bool()> save;
			/// <summary>ファイルから読み直す（変更は捨てる）</summary>
			std::function<void()> reload;
			/// <summary>開く（保存の確認は済んでいる）</summary>
			std::function<bool(const std::string& nameOrPath, std::string& error)> open;
			/// <summary>基本の形で作って開く（保存の確認は済んでいる）</summary>
			std::function<bool(const std::string& nameWithFolder, std::string& error)> createAndOpen;
			std::function<bool(const std::string& nameWithFolder, std::string& error)> saveAs;
		};

		// --- 描く ---
		/// <summary>メニューバーの中身（File と Scene）。Application がメニューバーを開いてから呼ぶ</summary>
		void DrawMainMenu(const Context& context);
		/// <summary>窓とショートカット。パネルと同じ所（ImGui のいちばん外）で毎フレーム呼ぶ</summary>
		void DrawPopups(const Context& context);

		// --- 頼む ---
		/// <summary>メニューと同じことを外から頼む（コマンドパレット）。シーンを切り替えると SceneMenu も作り直されるので、頼みは static に置き、次に描く SceneMenu が受ける</summary>
		enum class Request { None, NewScene, OpenScene, Save, SaveAs };
		static void RequestFromOutside(Request request);

		/// <summary>開く。編集中に保存していない変更があれば、先に聞く</summary>
		void RequestOpen(const Context& context, const std::string& nameOrPath);

		/// <summary>編集中に保存していない変更があれば聞いてから、無ければすぐ `action`</summary>
		void RunAfterSaveCheck(const Context& context, const std::string& what, std::function<void()> action);

	private:
		// --- Scene メニューの中身 ---
		void DrawSceneMenu(const Context& context);
		void DrawFolder(const Context& context, const std::string& group);
		void DrawSceneItem(const Context& context, const SceneCatalog::Entry& entry, const char* hint);
		void DrawSceneList(const Context& context, bool forOpenWindow);

		/// <summary>メニューを開いた瞬間に読んだ一覧</summary>
		std::vector<SceneCatalog::Entry> entries_;
		std::string startup_;
		std::array<char, 64> search_ = {};

		/// <summary>次のフレームで開く窓の名前（メニューの中からは ImGui の ID の場所が違うので、外で開く）</summary>
		std::string openRequest_;
		/// <summary>保存の確認の後にすること</summary>
		std::function<void()> pending_;
		std::string pendingWhat_;
		/// <summary>名前を打つ窓（新しいシーン・別名で保存）</summary>
		std::array<char, 128> nameInput_ = {};
		std::string nameError_;
		/// <summary>開く窓で選んでいるシーン</summary>
		std::string openSelected_;
	};
}
