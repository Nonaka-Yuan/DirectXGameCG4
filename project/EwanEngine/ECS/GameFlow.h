#pragma once
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "Math/MyMath.h"

namespace EwanEngine {

	/// <summary>
	/// ゲームの流れ（シーンのつながり）。ゲームフォルダの'resources/game_flow.json'に一本。Game Flow Editor で描く。
	/// </summary>
	/// <remarks>
	/// - ノード＝シーン（名前）。`"*"` は「どこからでも」（ここから出る出口は、どのシーンからでも使える）。
	/// - 出口＝線。`from` のシーンで C# が `Scene.Exit("clear")` と言うと、`to` のシーンへ線の暗転で移る。**シーンは次のシーンの名前を知らない。**
	///   探す順は「今のシーンの出口」→「どこからでも の出口」。
	/// - 値＝シーンをまたぐ値（GameState）の宣言（名前・型・初期値）。宣言が1つでもあれば、宣言に無いキーを C# が読み書きすると問題として報告する。
	///   起動時と、エディタで再生を始めたときに、まだ無い値だけ初期値を入れる。
	/// - ファイルが無ければ空（出口なし・確かめない）で動く。ImGui に依存しない。詳しくは docs/design/game_flow.md。
	/// </remarks>
	namespace GameFlow {

		/// <summary>ゲームのフォルダからの場所</summary>
		inline constexpr const char* kPath = "resources/game_flow.json";
		/// <summary>「どこからでも」の箱のシーン名</summary>
		inline constexpr const char* kAnyScene = "*";

		//=============================================================================
		// 箱（Node）
		//=============================================================================


		/// <summary>グラフの箱1つ（シーン1つ）</summary>
		struct Node {
			/// <summary>シーンの名前</summary>
			std::string scene;
			/// <summary>エディタの置き場所</summary>
			MyMath::Vector2 position{ 0.0f, 0.0f };
		};

		//=============================================================================
		// 出口（Exit）
		//=============================================================================


		/// <summary>出口の線1本</summary>
		struct Exit {
			/// <summary>出るシーンの名前か "*"</summary>
			std::string from;
			/// <summary>出口の名前（C# の Scene.Exit に書く名前）</summary>
			std::string name;
			/// <summary>行き先のシーン名</summary>
			std::string to;
			/// <summary>暗転の長さ（覆う・明けるそれぞれ。0で暗転しない）</summary>
			int fadeFrames = 12;
			/// <summary>暗転の色（0〜1）</summary>
			MyMath::Vector3 fadeColor{ 0.0f, 0.0f, 0.0f };
			/// <summary>宣言した値を全部初期値に戻してから次のシーンに入る（ニューゲーム・タイトルへ戻る）</summary>
			bool resetValues = false;
		};

		//=============================================================================
		// 値の宣言（Value）
		//=============================================================================


		/// <summary>シーンをまたぐ値（GameState）の宣言1つ</summary>
		struct Value {
			std::string name;
			/// <summary>型名。`bool` `int` `float` `string` のいずれか</summary>
			std::string type = "int";
			nlohmann::json defaultValue = 0;
		};

		//=============================================================================
		// 表（Graph）
		//=============================================================================


		/// <summary>ゲームの流れの表全体（game_flow.json の中身）</summary>
		struct Graph {
			std::vector<Node> nodes;
			std::vector<Exit> exits;
			std::vector<Value> values;
		};

		//=============================================================================
		// 読む・書く
		//=============================================================================


		/// <summary>ファイルを読む</summary>
		void Load();
		/// <summary>今の表</summary>
		const Graph& Get();
		/// <summary>表をファイルに書き、今の表に差し替える</summary>
		bool Save(const Graph& graph,std::string* error);
		/// <summary>直してほしいところ</summary>
		std::vector<std::string> Validate(const Graph& graph);

		/// <summary>表を JSON にする</summary>
		nlohmann::ordered_json ToJson(const Graph& graph);
		/// <summary>jsonから表を作る</summary>
		Graph FromJson(const nlohmann::ordered_json& json,std::vector<std::string>* problems);
		/// <summary>型の既定の初期化</summary>
		nlohmann::json DefaultFor(const std::string& type);

		//=============================================================================
		// ゲームから
		//=============================================================================


		/// <summary>今のシーンから名前の出口を通る</summary>
		bool TakeExit(const std::string& exitName, std::string* error);
		/// <summary>最後に通った出口</summary>
		const Exit* LastTaken();
		/// <summary>シーンを読む前に呼ぶ。</summary>
		void OnSceneEntered();
		/// <summary>宣言した値に初期値を入れる。</summary>
		void ApplyDefaults(bool resetAll);
		/// <summary>C# が GameState を読み書きするときに呼ぶ。</summary>
		void CheckAccess(const std::string& key, const nlohmann::json* written);
	}
}

