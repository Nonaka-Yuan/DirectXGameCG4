#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

namespace EwanEngine::CommandPalette {

	/// <summary>
	/// コマンドパレット（Debug）。P（と Ctrl+Shift+P）で開き、打って絞り、Enter で実行する。
	/// </summary>
	/// <remarks>
	/// - 並ぶのは「命令の表」。エンジンの分（パネルを出す・手引きの章・ゲームを作り直す）はここで作り、
	///   ゲームの分（ファイル・再生・編集・表示）は持ち主が `Register` で足す。持ち主が消えるときは `UnregisterOwner`。
	/// - **実行はフレームの頭**（`RunPending`。窓口の命令と同じ所）。パレットで選んだ瞬間は ImGui を描いている途中なので、
	///   構造を変える命令（再生・停止・元に戻す）をそこで走らせない。
	/// - 多くの命令は窓口の命令を呼ぶだけ（`Remote`）。保存の確認が要る物（新しいシーンなど）は、メニューと同じ窓を開く。
	/// - 表とその実行（`palette.list` / `palette.run`）は ImGui が無くても動く（Development の台本で確かめる）。描くのは Debug だけ。
	/// 設計は docs/design/editor.md の「コマンドパレット」。TomoEngine のパレット（スコア・履歴）に合わせた。
	/// </remarks>
	struct Command {
		/// <summary>名前（窓口の palette.run と履歴で使う）。"play.start"・"panel.Hierarchy" など</summary>
		std::string id;
		/// <summary>見える名前（日本語）</summary>
		std::string label;
		/// <summary>分類（ファイル・再生・編集・表示・パネル・ヘルプ・エンジン）</summary>
		std::string category;
		/// <summary>同じことをするキー（見せるだけ）</summary>
		std::string shortcut;
		/// <summary>実行（フレームの頭で呼ぶ）</summary>
		std::function<void()> run;
		/// <summary>今使えるか（無ければいつも）。使えない物は灰色で、選んでも実行しない</summary>
		std::function<bool()> enabled;
	};

	/// <summary>命令を足す（同じ id があれば置き換える）。owner は外すときの目印</summary>
	void Register(const void* owner, Command command);
	void UnregisterOwner(const void* owner);

	/// <summary>窓口の命令をその場で呼んで答えを返す。失敗なら nullopt（ログと、パレットの下の行に出す）。run の中から使う</summary>
	std::optional<nlohmann::json> Call(const std::string& name, const nlohmann::json& args = nlohmann::json::object());

	/// <summary>窓口の命令を呼ぶ run を作る。失敗はログと、パレットの下の行に出す</summary>
	std::function<void()> Remote(std::string name, nlohmann::json args = nlohmann::json::object());

	/// <summary>今並ぶ命令の全部（足された物＋パネル＋手引きの章）</summary>
	std::vector<Command> All();

	/// <summary>id の命令をすぐ実行する（フレームの頭から呼ぶこと）。無い・使えなければ false</summary>
	bool Run(const std::string& id, std::string* error = nullptr);

	/// <summary>開く（次のフレームから。開いたキーの字が検索欄に入らないように）</summary>
	void Open();
	void Close();
	void Toggle();
	bool IsOpen();

	/// <summary>エンジンの命令を足し、窓口の命令（palette.* と editor.panel）を載せる。Application が起動時に1回</summary>
	void Initialize();
	/// <summary>Application が毎フレームのパネルの後に呼ぶ（Debug だけ描く）</summary>
	void Draw();
	/// <summary>Application がフレームの頭（窓口の命令の後）で呼ぶ。パレットで選んだ命令をここで実行する</summary>
	void RunPending();
}
