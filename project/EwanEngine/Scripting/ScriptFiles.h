#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace EwanEngine::ScriptFiles {

	/// <summary>
	/// 今のゲームの C# のファイル（`Games/名前/scripts/`）を扱う。一覧・探す・開く・新しく作る（エディタのメニューと窓口の `script.*` から）。
	/// </summary>
	/// <remarks>開くのは Windows で .cs に関連付けられたアプリ。作ったファイルは、Debug なら実行中の入れ替えが見つけて部品になる（`Scripting/CLAUDE.md`）。</remarks>

	/// <summary>.cs のファイルの名前（拡張子なし。名前の順。obj と bin は見ない）</summary>
	std::vector<std::string> List();

	/// <summary>
	/// 部品の名前からファイルを探す。まずファイルの名前で、無ければ中の `class 名前` で。無ければ空
	/// </summary>
	std::filesystem::path Find(const std::string& name);

	/// <summary>Find したファイルを開く。開けなければ scripts フォルダを開いて false（理由は error）</summary>
	bool Open(const std::string& name, std::string* error = nullptr);

	/// <summary>新しいスクリプトの名前を確かめる。よければ空、だめなら理由</summary>
	std::string ValidateNewName(const std::string& name);

	/// <summary>ひな形の `名前.cs` を作る（中身は Behaviour）。名前空間は csproj の RootNamespace</summary>
	bool Create(const std::string& name, std::string* error = nullptr);

	/// <summary>ファイルを作るたびに増える（Assets が一覧を読み直すのに使う）</summary>
	uint32_t Generation();

	/// <summary>窓口の命令 script.*（最初に1回）</summary>
	void RegisterRemoteCommands();
}
