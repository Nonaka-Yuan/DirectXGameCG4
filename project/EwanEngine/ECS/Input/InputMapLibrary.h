#pragma once
#include <memory>
#include <string>
#include <vector>

#include "InputMap.h"

/// 割り当ての表（resources/input/*.json）を、パスごとに1つにして配る。
///
/// - `InputCommand` は毎回の更新で `Get` から受け取る。同じファイルを使う物は同じ表を指す。
/// - `Save` で書いたら、その場で配る表を差し替える（エディタ・窓口の inputmap.set）。
/// - 手で書き換えたら `Poll` が気づいて読み直す（約0.5秒ごと）。読み直して壊れていたら、前の表のまま動かす。
/// - 配る表は書き換えない。直すときは写しを取って `Save` する（`InputMap::EditActions` は写しにだけ使う）。
/// - パスはゲームのフォルダから（`resources/input/default.json`。InputCommand の `map` と同じ書き方）。
namespace EwanEngine::InputMapLibrary {

	/// <summary>表の置き場所（ゲームのフォルダから）</summary>
	inline constexpr const char* kDirectory = "resources/input";

	// --- 配る ---
	/// <summary>
	/// パスの表。初めて頼まれたときに読む。読めなければ nullptr（問題は1回だけ。直したら Poll が読み直す）
	/// </summary>
	std::shared_ptr<InputMap> Get(const std::string& path);
	/// <summary>今すぐ読み直す（Inspector の「読み直す」）。壊れていれば nullptr になる</summary>
	void Reload(const std::string& path);
	/// <summary>読んだファイルの書き換えを見る。毎フレーム呼ぶ（中で間引く）</summary>
	void Poll();

	// --- 書く ---
	/// <summary>ファイルに書いて、配る表を差し替える。書けなければ false と error</summary>
	bool Save(const std::string& path, const InputMap& map, std::string* error = nullptr);
	/// <summary>`resources/input/<名前>.json` の形か（窓口とエディタが書いてよいファイル）</summary>
	bool IsEditablePath(const std::string& path);

	// --- 一覧・片付け ---
	/// <summary>`resources/input/*.json` のパス（名前順）</summary>
	std::vector<std::string> ListFiles();
	/// <summary>覚えている表を全部捨てる（別のゲームを開くとき。パスはゲームのフォルダからなので）</summary>
	void Clear();
	/// <summary>窓口の命令 inputmap.list / get / set を載せる（1回だけ）</summary>
	void RegisterRemoteCommands();

}