#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "IGame.h"

/// ゲームの一覧と、どのゲームを開くか（1つの exe がゲームのフォルダを開く。Unity Hub と同じ考え方）。
///
/// - 1本のゲーム = `Games/<名前>/`（目印は `game.json`。中は `resources/` と `scripts/`）。ゲームごとの C++ は無い。
/// - 開くゲーム: 起動の引数 `-game <名前>` ＞ 前回開いていたゲーム（exe の隣の `last_game.txt`）＞ 名前の順で最初の1つ。
/// - 切り替えは「選び直してゲームを作り直す」（`Select` → `RequestRestartGame`。今のゲームを全部片付けてから次を始める）。
/// 詳しくは docs/design/games.md。

namespace EwanEngine::GameCatalog {

	struct Entry {
		/// <summary>フォルダの名前（-game に渡す名前）</summary>
		std::string name;
		/// <summary>game.json の title（無ければ name）</summary>
		std::string title;
		std::filesystem::path folder;
		/// <summary>scripts/ の中の .csproj の名前（拡張子なし）。無ければ空（C# を使わない）</summary>
		std::string scriptProject;
	};

	/// <summary>Games/ の中のゲーム（game.json のあるフォルダ。名前の順）</summary>
	std::vector<Entry> List();

	/// <summary>次に開く（今開いている）ゲームの名前。決まっていなければ -game ＞ 前回 ＞ 最初の1つで決める</summary>
	std::string Selected();

	/// <summary>次に作り直したときに開くゲームを決め、前回のゲームとして覚える。無い名前なら false</summary>
	bool Select(const std::string& name);

	/// <summary>
	/// 新しいゲームの雛形を書く（game.json・基本のシーン・入力の割り当て・C# のプロジェクトと最初のスクリプト）。開くのは呼んだ側
	/// </summary>
	bool Create(const std::string& name, std::string* error);

	/// <summary>新しいゲームの名前として使えるか。使えなければ理由（英語。窓口の返事と同じ）</summary>
	std::string ValidateNewName(const std::string& name);

	/// <summary>`EwanEngine::Run` に渡す作り方。呼ばれるたびに、選んでいるゲームの DataDrivenGame を作る</summary>
	GameFactory Factory();

	/// <summary>窓口の命令（game.list / game.new / game.open）を載せる（Run の中で1回）</summary>
	void RegisterRemoteCommands();
}
