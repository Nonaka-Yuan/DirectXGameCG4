#include "InputMapLibrary.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <unordered_map>

#include "externals/nlohmann/json.hpp"

#include "ECS/SceneSerializer.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine::InputMapLibrary {


	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>書き換えを見る間隔（Poll の回数。毎フレーム呼ぶので約0.5秒）</summary>
		constexpr int kPollInterval = 30;

		/// <summary>覚えている表1つ</summary>
		struct Entry {
			/// <summary>配っている表。読めなければ nullptr</summary>
			std::shared_ptr<InputMap> map;
			/// <summary>読んだときのファイルの時刻（無ければ空の値）</summary>
			fs::file_time_type time{};
		};

		std::unordered_map<std::string, Entry> g_entries;
		int g_pollCounter = 0;
		bool g_commandsRegistered = false;

		// ===== UTF-8 の文字をパスにする =====
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== ファイルの書いた時刻 =====
		/// <summary>無い・読めないなら空の値（あとで作られたら時刻が変わって気づける）</summary>
		fs::file_time_type WriteTime(const std::string& path) {
			std::error_code ec;
			const fs::file_time_type time = fs::last_write_time(ToPath(path), ec);
			return ec ? fs::file_time_type{} : time;
		}

		// ===== 窓口の答えにする =====
		/// <summary>ordered_json と json は別の型なので、文字を通して写す</summary>
		json ToReply(const InputMap& map) { return json::parse(map.ToJson().dump()); }

	}

	//=============================================================================
	// 配る
	//=============================================================================


	// ===== パスの表 =====
	std::shared_ptr<InputMap> Get(const std::string& path) {
		auto it = g_entries.find(path);
		if (it == g_entries.end()) {
			// 初めて頼まれた: 読んで覚える（読めなくても覚える。毎回読み直して問題を出し続けないため）
			Entry entry;
			entry.time = WriteTime(path);
			entry.map = InputMap::Load(path);
			it = g_entries.emplace(path, std::move(entry)).first;
		}
		return it->second.map;
	}

	// ===== 今すぐ読み直す =====
	void Reload(const std::string& path) {
		Entry& entry = g_entries[path];
		entry.time = WriteTime(path);
		entry.map = InputMap::Load(path);
	}

	// ===== 書き換えを見る =====
	void Poll() {
		if (++g_pollCounter < kPollInterval) { return; }
		g_pollCounter = 0;
		for (auto& [path, entry] : g_entries) {
			const fs::file_time_type time = WriteTime(path);
			if (time == entry.time) { continue; }
			entry.time = time;
			// 書きかけで壊れた JSON のときは、前の表のまま動かす（問題は Load が出す）
			if (std::shared_ptr<InputMap> map = InputMap::Load(path)) {
				entry.map = std::move(map);
				Log("[Input] reloaded " + path + "\n");
			}
		}
	}

	//=============================================================================
	// 書く
	//=============================================================================


	// ===== ファイルに書いて差し替える =====
	bool Save(const std::string& path, const InputMap& map, std::string* error) {
		// --- 書く ---
		// 新しいゲームには resources/input が無いことがあるので、フォルダから作る
		std::error_code ec;
		fs::create_directories(ToPath(path).parent_path(), ec);
		{
			std::ofstream file(ToPath(path));
			if (!file.is_open()) {
				if (error) { *error = "cannot write " + path; }
				return false;
			}
			// シーンと同じ書き方（数・文字だけの配列は1行。git の差分を読めるように）
			file << SceneSerializer::ToText(map.ToJson());
		} // ここでファイルを閉じてから時刻を読む

		// --- 配る表を差し替える ---
		// 写しを配る（呼んだ側が持っている map をこの後も書き換えるため）
		Entry& entry = g_entries[path];
		entry.map = std::make_shared<InputMap>(map);
		entry.time = WriteTime(path);
		return true;
	}

	// ===== 書いてよいファイルか =====
	bool IsEditablePath(const std::string& path) {
		const std::string prefix = std::string(kDirectory) + "/";
		// resources/input の直下の .json だけ（.. や \ で外へ出ない・下のフォルダへも行かない）
		return path.starts_with(prefix) && path.ends_with(".json") && path.size() > prefix.size() + 5
			&& path.find("..") == std::string::npos && path.find('\\') == std::string::npos
			&& path.find('/', prefix.size()) == std::string::npos;
	}

	//=============================================================================
	// 一覧・片付け
	//=============================================================================


	// ===== resources/input の表の一覧 =====
	std::vector<std::string> ListFiles() {
		std::vector<std::string> files;
		std::error_code ec;
		// directory_iterator はフォルダの直下を1つずつ回す（ec 付きなら、フォルダが無くても投げずに空）
		for (const fs::directory_entry& e : fs::directory_iterator(ToPath(kDirectory), ec)) {
			if (!e.is_regular_file() || e.path().extension() != ".json") { continue; }
			const std::u8string name = e.path().filename().u8string();
			files.push_back(std::string(kDirectory) + "/" + std::string(name.begin(), name.end()));
		}
		std::sort(files.begin(), files.end());
		return files;
	}

	// ===== 覚えている表を全部捨てる =====
	void Clear() {
		g_entries.clear();
		g_pollCounter = 0;
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== inputmap.* を載せる =====
	void RegisterRemoteCommands() {
		if (g_commandsRegistered) { return; }
		g_commandsRegistered = true;
		using Result = std::optional<json>;

		// --- 一覧 ---
		RemoteConsole::Register("inputmap.list", "input map files (resources/input/*.json) and the control names you can bind",
			[](const json&, uint64_t) -> Result {
				return json{ { "files", ListFiles() }, { "controls", ControlNames() } };
			});

		// --- 読む ---
		RemoteConsole::Register("inputmap.get", "an input map as the game uses it now (same shape as the file). args: {file: \"resources/input/default.json\"}",
			[](const json& args, uint64_t) -> Result {
				const std::string path = args.at("file").get<std::string>();
				const std::shared_ptr<InputMap> map = Get(path);
				if (!map) { throw std::runtime_error("cannot read " + path); }
				return ToReply(*map);
			});

		// --- 1つ書き換えて保存 ---
		RemoteConsole::Register("inputmap.set",
			"add or replace one action (value: {type, bindings, doubleTapSeconds?}) or remove it (value: null), and save the file at once. "
			"args: {file: \"resources/input/<name>.json\", action, value}",
			[](const json& args, uint64_t) -> Result {
				const std::string path = args.at("file").get<std::string>();
				if (!IsEditablePath(path)) { throw std::runtime_error("file must be resources/input/<name>.json: " + path); }
				const std::string name = args.at("action").get<std::string>();
				if (name.empty()) { throw std::runtime_error("action name is empty"); }

				// 配っている表は書き換えず、写しを直して Save で差し替える（無いファイルなら空から作る）
				InputMap map;
				if (fs::exists(ToPath(path))) {
					const std::shared_ptr<InputMap> current = Get(path);
					if (!current) { throw std::runtime_error("cannot read " + path + " (fix the JSON first)"); }
					map = *current;
				}
				std::vector<InputActionDef>& actions = map.EditActions();
				const int index = map.FindIndex(name);
				const json& value = args.at("value");
				if (value.is_null()) {
					if (index < 0) { throw std::runtime_error("no action " + name + " in " + path); }
					actions.erase(actions.begin() + index);
				} else {
					// 知らない名前があれば、書かずに断る（ファイルを読むときと違って、飛ばして書くと気づけない）
					std::vector<std::string> errors;
					InputActionDef def = InputMap::ParseAction(name, ordered_json::parse(value.dump()), path, &errors);
					if (!errors.empty()) { throw std::runtime_error(errors.front()); }
					if (index >= 0) { actions[index] = std::move(def); } else { actions.push_back(std::move(def)); }
				}

				std::string error;
				if (!Save(path, map, &error)) { throw std::runtime_error(error); }
				return ToReply(map);
			});
	}
}