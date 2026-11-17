#include "SceneFlow.h"
#include "EcsScene.h"
#include "GameState.h"
#include "GameFlow.h"
#include "SceneCatalog.h"
#include "SceneSerializer.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Base/WinApp.h"
#include "Debug/RemoteConsole.h"
#include "Framework/LaunchOptions.h"
#include "Scene/FadeTransition.h"
#include "Scene/SceneManager.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <Windows.h>

using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine {

	namespace {
		SceneFlow* g_active = nullptr;

		constexpr const char* kEditorStatePath = "editor_scenes.json";
		constexpr const char* kTemplatePath = "resources/templates/scene_basic.json";

		constexpr const char* kCommandNames[] = {
			"scene.list", "scene.new", "scene.startup", "gamestate.get", "gamestate.set", "gamestate.clear",
			"flow.get","flow.exit"
		};

		std::filesystem::path ToPath(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

		bool FileExists(const std::string& path) {
			std::error_code ec;
			return std::filesystem::is_regular_file(ToPath(path), ec);
		}

		/// <summary>JSON のファイルを読む。無い・壊れていれば discarded</summary>
		ordered_json ReadJson(const std::string& path) {
			std::ifstream file(ToPath(path));
			if (!file.is_open()) { return ordered_json(ordered_json::value_t::discarded); }
			return ordered_json::parse(file, nullptr, false);
		}

	}

	SceneFlow::SceneFlow(SceneManager& scenes, std::string fallbackStartPath)
		: scenes_(scenes), fallbackStartPath_(std::move(fallbackStartPath)) {
		g_active = this;
		LoadEditorState();
		// ゲームの流れ
		GameFlow::Load();
		RegisterRemoteCommands();
	}

	SceneFlow::~SceneFlow() {
		for (const char* name : kCommandNames) { RemoteConsole::Unregister(name); }
		if (g_active == this) { g_active = nullptr; }
	}

	SceneFlow* SceneFlow::Active() {
		return g_active;
	}

	bool SceneFlow::RemembersScenes() const {
#ifdef USE_IMGUI
		const LaunchOptions& options = GetLaunchOptions();
		return !options.smoke && options.test.empty();
#else
		return false;
#endif
	}

	void SceneFlow::Start() {
		// 同じ名前のシーンが2つあると、名前で呼べない。起動したときに1回だけ知らせる
		SceneCatalog::ReportDuplicates();

		std::string path;
		std::string error;
		if (const std::string& launch = GetLaunchOptions().scene; !launch.empty()) {
			// 起動の引数がいちばん強い（起動テストで別のシーンを試すため）。名前でもパスでもよい
			if (auto resolved = SceneCatalog::Resolve(launch, &error)) { path = *resolved; }
			else { ReportProblem("[Scene] -scene: " + error + "\n"); }
		}
		if (path.empty() && RemembersScenes() && !lastScenePath_.empty() && FileExists(lastScenePath_)) {
			// エディタは前回の続きから（Unreal の Editor Startup Map と Game Default Map の分け方）
			path = lastScenePath_;
		}
		// 使わなくても、game.json の書き間違いは起動したときに知らせる
		const std::string startup = ReadStartupScene(true);
		if (path.empty()) {
			if (!startup.empty()) {
				if (auto found = SceneCatalog::Find(startup, &error)) { path = *found; }
				else { ReportProblem(std::string("[Scene] ") + kGameConfigPath + " startScene: " + error + "\n"); }
			}
		}
		if (path.empty()) { path = fallbackStartPath_; }

		// 宣言した値の初期値
		GameFlow::ApplyDefaults(false);
		Log("[Scene] start: " + path + "\n");
		scenes_.Start(MakeScene(path));
	}

	std::unique_ptr<IScene> SceneFlow::MakeScene(const std::string& path) {
		return std::make_unique<EcsScene>(path);
	}

	bool SceneFlow::Open(const std::string& nameOrPath, bool fade, std::string* error) {
		return OpenWith(nameOrPath, fade ? std::make_unique<FadeTransition>() : nullptr, error);
	}

	bool SceneFlow::OpenWith(const std::string& nameOrPath, std::unique_ptr<ISceneTransition> transition, std::string* error) {
		if (changing_ || scenes_.IsTransitioning()) {
			if (error) { *error = "another scene change is in progress"; }
			return false;
		}
		const std::optional<std::string> path = SceneCatalog::Resolve(nameOrPath, error);
		if (!path) { return false; }
		changing_ = true;
		Log("[Scene] open: " + *path + (transition ? " (fade)" : "") + "\n");
		scenes_.Change(MakeScene(*path), std::move(transition));
		return true;
	}

	void SceneFlow::ReturnToOrigin(std::unique_ptr<PlayOrigin> origin) {
		if (!origin) { return; }
		// 停止はすぐ効いてほしいので暗転しない
		const std::string path = origin->scenePath;
		restore_ = std::move(origin);
		continuing_.reset();
		changing_ = true;
		Log("[Scene] stop: back to " + path + "\n");
		scenes_.Change(MakeScene(path), nullptr);
	}

	void SceneFlow::HandOver(std::unique_ptr<PlayOrigin> origin) {
		// 切り替えの途中でなければ、ゲームの終わり（作り直し）なので捨てる
		if (changing_ && !restore_) { continuing_ = std::move(origin); }
	}

	std::unique_ptr<PlayOrigin> SceneFlow::TakeContinuingPlay() {
		changing_ = false;
		return std::move(continuing_);
	}

	std::unique_ptr<PlayOrigin> SceneFlow::TakeRestore() {
		changing_ = false;
		return std::move(restore_);
	}

	void SceneFlow::OnSceneOpened(const std::string& path) {
		currentPath_ = path;
		if (!RemembersScenes()) { return; }
		const std::string name = SceneCatalog::NameOf(path);
		std::erase(recent_, name);
		recent_.insert(recent_.begin(), name);
		if (recent_.size() > kMaxRecent) { recent_.resize(kMaxRecent); }
		lastScenePath_ = path;
		SaveEditorState();
	}

	std::string SceneFlow::CurrentName() const {
		return currentPath_.empty() ? std::string() : SceneCatalog::NameOf(currentPath_);
	}

	std::string SceneFlow::StartupScene() const {
		return ReadStartupScene(false);
	}

	std::string SceneFlow::ReadStartupScene(bool report) {
		auto problem = [report](const std::string& message) {
			if (report) { ReportProblem(std::string("[Scene] ") + kGameConfigPath + ": " + message + "\n"); }
		};
		const ordered_json config = ReadJson(kGameConfigPath);
		if (config.is_discarded()) {
			// ファイルが無いのは既定で動く。あるのに読めないのは直してほしい
			if (FileExists(kGameConfigPath)) { problem("not valid JSON"); }
			return {};
		}
		if (!config.is_object()) {
			problem("must be an object");
			return {};
		}
		// キーの打ち間違いは黙って既定値になるので知らせる
		for (const auto& [key, value] : config.items()) {
			if (key != "startScene" && key != "title" && key != "description" && key != "audio" && key != "scripts") { problem("unknown key \"" + key + "\""); }
		}
		if (!config.contains("startScene")) { return {}; }
		if (!config["startScene"].is_string()) {
			problem("startScene must be a scene name (string)");
			return {};
		}
		return config["startScene"].get<std::string>();
	}

	bool SceneFlow::SetStartupScene(const std::string& name, std::string* error) {
		if (!name.empty() && !SceneCatalog::Find(name, error)) { return false; }
		ordered_json config = ReadJson(kGameConfigPath);
		if (config.is_discarded() || !config.is_object()) { config = ordered_json::object(); }
		if (name.empty()) { config.erase("startScene"); } else { config["startScene"] = name; }
		std::ofstream file(ToPath(kGameConfigPath));
		if (!file.is_open()) {
			if (error) { *error = std::string("cannot write ") + kGameConfigPath; }
			return false;
		}
		file << SceneSerializer::ToText(config);
		Log("[Scene] startup scene: " + (name.empty() ? std::string("(none)") : name) + "\n");
		return true;
	}

	bool SceneFlow::CreateScene(const std::string& nameWithFolder, std::string* createdPath, std::string* error) {
		if (const std::string problem = SceneCatalog::ValidateNewName(nameWithFolder); !problem.empty()) {
			if (error) { *error = problem; }
			return false;
		}
		ordered_json content = ReadJson(EngineAsset(kTemplatePath));
		if (content.is_discarded() || !content.is_object()) {
			// ひな形が無くても作れるようにする（空のシーン）。エンジンのファイルが欠けているのは直してほしい
			ReportProblem(std::string("[Scene] scene template missing or broken: ") + kTemplatePath + "\n");
			content = ordered_json{ { "systems", ordered_json::array() }, { "entities", ordered_json::array() } };
		}
		const std::string path = SceneCatalog::PathForNewName(nameWithFolder);
		std::error_code ec;
		std::filesystem::create_directories(ToPath(path).parent_path(), ec);
		std::ofstream file(ToPath(path));
		if (!file.is_open()) {
			if (error) { *error = "cannot write " + path; }
			return false;
		}
		file << SceneSerializer::ToText(content);
		Log("[Scene] created: " + path + "\n");
		if (createdPath) { *createdPath = path; }
		return true;
	}

	void SceneFlow::LoadEditorState() {
		if (!RemembersScenes()) { return; }
		const ordered_json state = ReadJson(kEditorStatePath);
		if (state.is_discarded() || !state.is_object()) { return; }
		const ordered_json recent = state.value("recent", ordered_json::array());
		for (const ordered_json& name : recent) {
			if (name.is_string() && recent_.size() < kMaxRecent) { recent_.push_back(name.get<std::string>()); }
		}
		lastScenePath_ = state.value("lastScene", std::string());
	}

	void SceneFlow::SaveEditorState() const {
		ordered_json state;
		state["lastScene"] = lastScenePath_;
		state["recent"] = recent_;
		std::ofstream file(ToPath(kEditorStatePath));
		if (file.is_open()) { file << SceneSerializer::ToText(state); }
	}

	void SceneFlow::RegisterRemoteCommands() {
		using Result = std::optional<json>;

		RemoteConsole::Register("scene.list", "scenes under resources/scenes (name, path, group, current, startup, duplicate) and names (just the names, to check that one exists)", [this](const json&, uint64_t) -> Result {
			const std::string startup = StartupScene();
			json list = json::array();
			json names = json::array();
			for (const SceneCatalog::Entry& e : SceneCatalog::List()) {
				names.push_back(e.name);
				list.push_back({ { "name", e.name }, { "path", e.path }, { "group", e.group },
					{ "current", e.path == currentPath_ }, { "startup", e.name == startup }, { "duplicate", e.duplicate } });
			}
			return json{ { "current", CurrentName() }, { "scenes", list }, { "names", names }, { "recent", recent_ } };
		});
		RemoteConsole::Register("scene.new",
			"create a scene from the basic template and open it. args: {name: \"stage1\" or \"stages/stage1\"}. Unsaved changes in the open scene are discarded",
			[this](const json& args, uint64_t) -> Result {
				std::string path;
				std::string error;
				if (!CreateScene(args.at("name").get<std::string>(), &path, &error)) { throw std::runtime_error(error); }
				if (!Open(path, false, &error)) { throw std::runtime_error(error); }
				return json{ { "created", path } };
			});
		RemoteConsole::Register("scene.startup", "read or set the startup scene (game.json in the game folder). args: {name?} (\"\" clears)", [this](const json& args, uint64_t) -> Result {
			if (args.contains("name")) {
				std::string error;
				if (!SetStartupScene(args["name"].get<std::string>(), &error)) { throw std::runtime_error(error); }
			}
			return json{ { "startup", StartupScene() } };
		});

		RemoteConsole::Register("gamestate.get", "values kept across scenes. args: {key?} (omit for all)", [](const json& args, uint64_t) -> Result {
			if (args.contains("key")) { return json{ { "value", GameState::Get(args["key"].get<std::string>()) } }; }
			return GameState::All();
		});
		RemoteConsole::Register("gamestate.set", "set a value kept across scenes. args: {key, value} (null removes)", [](const json& args, uint64_t) -> Result {
			GameState::Set(args.at("key").get<std::string>(), args.value("value", json()));
			return GameState::All();
		});
		RemoteConsole::Register("gamestate.clear", "remove every value kept across scenes", [](const json&, uint64_t) -> Result {
			GameState::Clear();
			return GameState::All();
		});
		RemoteConsole::Register("flow.get", "the game flow (resources/game_flow.json): current scene, graph, values (GameState), last exit taken, problems", [this](const json&, uint64_t) -> Result {
			json problems = json::array();
			for (const std::string& p : GameFlow::Validate(GameFlow::Get())) { problems.push_back(p); }
			const GameFlow::Exit* last = GameFlow::LastTaken();
			return json{
				{ "current", CurrentName() },
				{ "graph", json::parse(GameFlow::ToJson(GameFlow::Get()).dump()) },
				{ "values", GameState::All() },
				{ "lastExit", last ? json{ { "from", last->from }, { "exit", last->name }, { "to", last->to } } : json() },
				{ "problems", problems },
			};
		});
		RemoteConsole::Register("flow.exit", "leave the current scene through a named exit of the game flow (same as C# Scene.Exit). args: {exit}", [](const json& args, uint64_t) -> Result {
			std::string error;
			if (!GameFlow::TakeExit(args.at("exit").get<std::string>(), &error)) { throw std::runtime_error(error); }
			return json{ { "ok", true } };
		});
	}
}
