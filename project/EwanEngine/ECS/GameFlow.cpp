#include "GameFlow.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string_view>

#include "GameState.h"
#include "SceneCatalog.h"
#include "SceneFlow.h"
#include "SceneSerializer.h"
#include "Base/Logger.h"
#include "Scene/FadeTransition.h"

using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine::GameFlow {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		Graph g_graph;
		std::optional<Exit> g_lastTaken;
		/// <summary>通った出口が「値を戻す」。次のシーンを読む前に戻す</summary>
		bool g_pendingReset = false;
		/// <summary>もう知らせたキー（同じ書き間違いを毎フレーム出さない）</summary>
		std::set<std::string> g_reported;

		// ===== UTF-8 の文字からパスを作る =====
		std::filesystem::path ToPath(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(),utf8.end())); }

		// ===== 知っている型の名前か =====
		bool IsType(const std::string& type) { return type == "int" || type == "float" || type == "bool" || type == "string"; }

		// ===== 値が型に合うか =====
		/// <summary>値がその型として読めるか。float は整数も受ける（C# の SetFloat(3f) は "3" と書くため）</summary>
		bool Matches(const std::string& type, const json& v) {
			if (type == "int") { return v.is_number_integer() || (v.is_number_float() && v.get<double>() == std::floor(v.get<double>())); }
			if (type == "float") { return v.is_number(); }
			if (type == "bool") { return v.is_boolean(); }
			if (type == "string") { return v.is_string(); }
			return false;
		}

		// ===== 文字のキーを読む（無ければ空） =====
		std::string Str(const ordered_json& j, const char* key) {
			return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
		}

		// ===== 値の宣言を名前で探す =====
		const Value* FindValue(const std::string& name) {
			for (const Value& v : g_graph.values) { if (v.name == name) { return &v; } }
			return nullptr;
		}

		// ===== 出口を名前で探す =====
		/// <summary>出口を探す（今のシーン → どこからでも）。無ければ -1</summary>
		int FindExit(const std::string& scene, const std::string& name) {
			for (const std::string& from : { scene, std::string(kAnyScene) }) {
				for (size_t i = 0; i < g_graph.exits.size(); ++i) {
					if (g_graph.exits[i].from == from && g_graph.exits[i].name == name) { return static_cast<int>(i); }
				}
			}
			return -1;
		}
	}

	//=============================================================================
	// 読む・書く
	//=============================================================================


	// ===== 型の既定の初期値 =====
	json DefaultFor(const std::string& type) {
		if (type == "float") { return 0.0; }
		if (type == "bool") { return false; }
		if (type == "string") { return ""; }
		return 0;
	}

	// ===== JSON から表を作る =====
	Graph FromJson(const ordered_json& j, std::vector<std::string>* problems) {
		// --- 知らせる道具 ---
		auto problem = [problems](const std::string& message) { if (problems) { problems->push_back(message); } };
		// キーの打ち間違いは黙って既定値になるので知らせる
		auto checkKeys = [&](const ordered_json& o, std::initializer_list<std::string_view> known, const std::string& where) {
			for (const auto& [key, value] : o.items()) {
				if (std::find(known.begin(), known.end(), key) == known.end()) { problem(where + "unknown key \"" + key + "\""); }
			}
			};
		auto isNumbers = [](const ordered_json& a, size_t count) {
			return a.is_array() && a.size() == count && std::all_of(a.begin(), a.end(), [](const ordered_json& x) { return x.is_number(); });
			};

		// --- 一番上 ---
		Graph graph;
		if (!j.is_object()) { problem("must be an object"); return graph; }
		checkKeys(j, { "nodes", "exits", "values" }, "");
		// value() はコピーを返すので、いったん変数に受ける
		const ordered_json nodes = j.value("nodes", ordered_json::array());
		const ordered_json exits = j.value("exits", ordered_json::array());
		const ordered_json values = j.value("values", ordered_json::array());

		// --- 箱 ---
		for (const ordered_json& n : nodes) {
			if (!n.is_object()) { problem("nodes: each node must be an object"); continue; }
			checkKeys(n, { "scene", "position" }, "nodes: ");
			Node node;
			node.scene = Str(n, "scene");
			if (n.contains("position") && isNumbers(n["position"], 2)) {
				node.position = { n["position"][0].get<float>(), n["position"][1].get<float>() };
			}
			graph.nodes.push_back(node);
		}

		// --- 出口 ---
		for (const ordered_json& e : exits) {
			if (!e.is_object()) { problem("exits: each exit must be an object"); continue; }
			checkKeys(e, { "from", "exit", "to", "fadeFrames", "fadeColor", "resetValues" }, "exits: ");
			Exit exit;
			exit.from = Str(e, "from");
			exit.name = Str(e, "exit");
			exit.to = Str(e, "to");
			if (e.contains("fadeFrames") && e["fadeFrames"].is_number()) { exit.fadeFrames = (std::clamp)(e["fadeFrames"].get<int>(), 0, 600); }
			if (e.contains("fadeColor") && isNumbers(e["fadeColor"], 3)) {
				exit.fadeColor = { e["fadeColor"][0].get<float>(), e["fadeColor"][1].get<float>(), e["fadeColor"][2].get<float>() };
			}
			exit.resetValues = e.contains("resetValues") && e["resetValues"].is_boolean() && e["resetValues"].get<bool>();
			graph.exits.push_back(exit);
		}

		// --- 値の宣言 ---
		for (const ordered_json& v : values) {
			if (!v.is_object()) { problem("values: each value must be an object"); continue; }
			checkKeys(v, { "name", "type", "default" }, "values: ");
			Value value;
			value.name = Str(v, "name");
			if (v.contains("type")) { value.type = Str(v, "type"); }
			// ordered_json → json（GameState は json）
			value.defaultValue = v.contains("default") ? json::parse(v["default"].dump()) : DefaultFor(value.type);
			graph.values.push_back(value);
		}
		return graph;
	}

	// ===== 表を JSON にする =====
	ordered_json ToJson(const Graph& graph) {
		// --- 箱 ---
		ordered_json nodes = ordered_json::array();
		for (const Node& node : graph.nodes) {
			// 位置は整数に丸める（git の差分を読みやすく）
			nodes.push_back({ { "scene", node.scene }, { "position", { std::round(node.position.x), std::round(node.position.y) } } });
		}

		// --- 出口 ---
		ordered_json exits = ordered_json::array();
		for (const Exit& exit : graph.exits) {
			ordered_json e{ { "from", exit.from }, { "exit", exit.name }, { "to", exit.to }, { "fadeFrames", exit.fadeFrames } };
			// 既定（黒・戻さない）は書かない
			if (exit.fadeColor.x != 0.0f || exit.fadeColor.y != 0.0f || exit.fadeColor.z != 0.0f) { e["fadeColor"] = { exit.fadeColor.x, exit.fadeColor.y, exit.fadeColor.z }; }
			if (exit.resetValues) { e["resetValues"] = true; }
			exits.push_back(e);
		}

		// --- 値の宣言 ---
		ordered_json values = ordered_json::array();
		for (const Value& value : graph.values) {
			values.push_back({ { "name", value.name }, { "type", value.type }, { "default", ordered_json::parse(value.defaultValue.dump()) } });
		}
		ordered_json j;
		j["nodes"] = nodes;
		j["exits"] = exits;
		j["values"] = values;
		return j;
	}

	// ===== 表を確かめる =====
	std::vector<std::string> Validate(const Graph& graph) {
		std::vector<std::string> problems;
		// 名前で開けるシーン（同じ名前が2つある物は開けないので入れない）
		std::set<std::string> scenes;
		for (const SceneCatalog::Entry& e : SceneCatalog::List()) { if (!e.duplicate) { scenes.insert(e.name); } }

		// --- 箱（insert の .second が false なら、もう入っていた＝2つ目） ---
		std::set<std::string> onGraph;
		for (const Node& node : graph.nodes) {
			if (node.scene.empty()) { problems.push_back("a node has no scene"); continue; }
			if (!onGraph.insert(node.scene).second) { problems.push_back("scene " + node.scene + " is on the graph twice"); }
			if (node.scene != kAnyScene && !scenes.contains(node.scene)) { problems.push_back("scene " + node.scene + " not found in resources/scenes"); }
		}

		// --- 出口 ---
		std::set<std::string> exitKeys;
		for (const Exit& exit : graph.exits) {
			const std::string label = (exit.from == kAnyScene ? std::string("(any)") : exit.from) + "." + exit.name;
			if (exit.name.empty()) { problems.push_back("an exit from " + exit.from + " has no name"); } else if (!exitKeys.insert(exit.from + "." + exit.name).second) { problems.push_back("exit " + label + " is defined twice"); }
			if (!onGraph.contains(exit.from)) { problems.push_back("exit " + label + ": \"" + exit.from + "\" is not on the graph"); }
			if (exit.to.empty() || exit.to == kAnyScene) { problems.push_back("exit " + label + " has no destination"); } else if (!scenes.contains(exit.to)) { problems.push_back("exit " + label + ": scene " + exit.to + " not found"); }
		}

		// --- 値の宣言 ---
		std::set<std::string> names;
		for (const Value& value : graph.values) {
			if (value.name.empty()) { problems.push_back("a value has no name"); continue; }
			if (!names.insert(value.name).second) { problems.push_back("value " + value.name + " is declared twice"); }
			if (!IsType(value.type)) { problems.push_back("value " + value.name + ": unknown type \"" + value.type + "\" (int / float / bool / string)"); } else if (!Matches(value.type, value.defaultValue)) { problems.push_back("value " + value.name + ": default " + value.defaultValue.dump() + " is not " + value.type); }
		}
		return problems;
	}

	// ===== ファイルを読む =====
	void Load() {
		// --- 前の表を捨てる ---
		g_graph = {};
		g_lastTaken.reset();
		g_pendingReset = false;
		g_reported.clear();

		// --- 読んで確かめる ---
		std::ifstream file(ToPath(kPath));
		if (!file.is_open()) { return; } // 無ければ空で動く（出口なし・確かめない）
		const ordered_json j = ordered_json::parse(file, nullptr, false);
		if (j.is_discarded()) {
			ReportProblem(std::string("[Flow] ") + kPath + ": not valid JSON\n");
			return;
		}
		std::vector<std::string> problems;
		g_graph = FromJson(j, &problems);
		for (std::string& p : Validate(g_graph)) { problems.push_back(std::move(p)); }
		for (const std::string& p : problems) { ReportProblem(std::string("[Flow] ") + kPath + ": " + p + "\n"); }
		Log("[Flow] loaded: " + std::to_string(g_graph.nodes.size()) + " scenes, " + std::to_string(g_graph.exits.size()) + " exits, "
			+ std::to_string(g_graph.values.size()) + " values\n");
	}

	// ===== 今の表 =====
	const Graph& Get() { return g_graph; }

	// ===== ファイルに書いて差し替える =====
	bool Save(const Graph& graph, std::string* error) {
		std::ofstream file(ToPath(kPath));
		if (!file.is_open()) {
			if (error) { *error = std::string("cannot write ") + kPath; }
			return false;
		}
		file << SceneSerializer::ToText(ToJson(graph));
		g_graph = graph;
		// 宣言が変わったので、知らせ直す
		g_reported.clear();
		return true;
	}

	//=============================================================================
	// ゲームから
	//=============================================================================


	// ===== 名前の出口を通って次のシーンへ =====
	bool TakeExit(const std::string& exitName, std::string* error) {
		// --- 出口を探す ---
		SceneFlow* flow = SceneFlow::Active();
		if (!flow) {
			if (error) { *error = "scenes cannot be switched in this game"; }
			return false;
		}
		const std::string scene = flow->CurrentName();
		const int index = FindExit(scene, exitName);
		if (index < 0) {
			if (error) { *error = scene + " has no exit \"" + exitName + "\" (" + kPath + ")"; }
			return false;
		}
		// --- 暗転を付けて移る ---
		const Exit exit = g_graph.exits[index];
		std::unique_ptr<ISceneTransition> transition;
		if (exit.fadeFrames > 0) {
			transition = std::make_unique<FadeTransition>(exit.fadeFrames, exit.fadeFrames, MyMath::Vector4{ exit.fadeColor.x, exit.fadeColor.y, exit.fadeColor.z, 1.0f });
		}
		if (!flow->OpenWith(exit.to, std::move(transition), error)) { return false; }
		// 値を戻すのは次のシーンを読む直前（暗転の間、前のシーンの表示が 0 にならないように）
		g_pendingReset = exit.resetValues;
		g_lastTaken = exit;
		Log("[Flow] " + scene + " --" + exitName + "--> " + exit.to + (exit.resetValues ? " (reset values)" : "") + "\n");
		return true;
	}

	// ===== 最後に通った出口 =====
	const Exit* LastTaken() { return g_lastTaken ? &*g_lastTaken : nullptr; }

	// ===== シーンに入るとき（頼まれていれば値を戻す） =====
	void OnSceneEntered() {
		if (!g_pendingReset) { return; }
		g_pendingReset = false;
		ApplyDefaults(true);
	}

	// ===== 宣言した値に初期値を入れる =====
	void ApplyDefaults(bool resetAll) {
		for (const Value& v : g_graph.values) {
			if (v.name.empty()) { continue; }
			if (resetAll || GameState::Get(v.name).is_null()) { GameState::Set(v.name, v.defaultValue); }
		}
	}

	// ===== C# が読み書きしたキーを確かめる =====
	void CheckAccess(const std::string& key, const json* written) {
		// 宣言が1つも無いゲームは確かめない
		if (g_graph.values.empty()) { return; }
		const Value* value = FindValue(key);
		if (!value) {
			if (g_reported.insert(key).second) {
				ReportProblem("[Flow] GameState \"" + key + "\" is not declared (add it to values in " + kPath + " with the Game Flow Editor, or fix the spelling)\n");
			}
			return;
		}
		if (written && !written->is_null() && !Matches(value->type, *written) && g_reported.insert(key + "#type").second) {
			ReportProblem("[Flow] GameState \"" + key + "\" is declared as " + value->type + ", but " + written->dump() + " was written\n");
		}
	}
}