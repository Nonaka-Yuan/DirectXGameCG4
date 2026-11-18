#pragma once
#include <string>

#include "externals/nlohmann/json.hpp"

namespace EwanEngine {

	/// <summary>
	/// シーンをまたいで残る値の表（Unreal の GameInstance に置く値にあたる）。キー → 値（数・文字・真偽）。
	/// </summary>
	/// <remarks>
	/// - **シーンを切り替えても、C# を入れ替えても消えない。** 消えるのはゲームの作り直し（Restart Game）と `Clear` だけ。
	///   C# の static に置くと入れ替えで消えるので、スコア・進み具合・選んだキャラはここに置く。
	/// - 物（エンティティ）ではなく値だけを残す。物を残すと、どの World に居るのか・保存するのか・停止で戻すのかが決まらないため。
	/// - エディタの再生を始めたときに写し、停止で戻す（再生中に増えた点数が次の再生に持ち越されない）。
	/// - ImGui に依存しない。C# からは `GameState`、窓口からは `gamestate.*`。
	/// </remarks>
	namespace GameState {
		/// <summary>無ければ null</summary>
		nlohmann::json Get(const std::string& key);
		/// <summary>null を入れると消す</summary>
		void Set(const std::string& key, nlohmann::json value);
		/// <summary>キーを消す</summary>
		void Remove(const std::string& key);
		/// <summary>全部消す</summary>
		void Clear();

		/// <summary>全部（{ キー: 値 }）。再生の写しと窓口用</summary>
		nlohmann::json All();
		/// <summary>全部を差し替える（停止で戻すとき）</summary>
		void Replace(const nlohmann::json& all);
	}
}
