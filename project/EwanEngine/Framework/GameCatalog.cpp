#include "GameCatalog.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "externals/nlohmann/json.hpp"
#include <Windows.h>

#include "Application.h"
#include "DataDrivenGame.h"
#include "LaunchOptions.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace EwanEngine::GameCatalog {

	namespace {
		//=============================================================================
		// 内部の状態と道具
		//=============================================================================


		/// <summary>選んでいるゲーム（空ならまだ決めていない）</summary>
		std::string g_selected;
		bool g_commandsRegistered = false;

		// ===== パスを UTF-8 の文字列に =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		// ===== UTF-8 の文字列をパスに =====
		fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

		// ===== UTF-8 をワイド文字列に =====
		std::wstring Widen(const std::string& utf8) {
			if (utf8.empty()) { return {}; }
			const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
			std::wstring wide(static_cast<size_t>(size), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size);
			return wide;
		}

		// ===== 前回のゲームを覚えるファイル =====
		/// <summary>前回開いていたゲームを覚えるファイル（exe の隣。構成ごとに別。リポジトリには入らない）</summary>
		fs::path LastGameFile() { return GetExecutableDirectory() / L"last_game.txt"; }

		// ===== 前回のゲームを読む =====
		std::string ReadLastGame() {
			std::ifstream file(LastGameFile());
			std::string name;
			std::getline(file, name);
			return name;
		}

		// ===== 前回のゲームを書く =====
		void WriteLastGame(const std::string& name) {
			std::ofstream file(LastGameFile(), std::ios::trunc);
			file << name << "\n";
		}

		// ===== 名前でゲームを探す =====
		const Entry* FindEntry(const std::vector<Entry>& entries, const std::string& name) {
			for (const Entry& e : entries) { if (e.name == name) { return &e; } }
			return nullptr;
		}

		// ===== 文字をファイルに書く =====
		bool WriteText(const fs::path& path, const std::string& text, std::string* error) {
			std::error_code ec;
			fs::create_directories(path.parent_path(), ec);
			std::ofstream file(path, std::ios::binary);
			if (!file) { if (error) { *error = "cannot write " + ToUtf8(path); } return false; }
			file << text;
			return true;
		}

		// ===== エンジンのひな形を写す =====
		bool CopyTemplate(const std::string& templateName, const fs::path& to, std::string* error) {
			std::ifstream in(FromUtf8(EngineAsset("resources/templates/" + templateName)), std::ios::binary);
			if (!in) { if (error) { *error = "engine template not found: " + templateName; } return false; }
			std::stringstream text;
			text << in.rdbuf();
			return WriteText(to, text.str(), error);
		}
	}

	//=============================================================================
	// ゲームの一覧と選ぶ
	//=============================================================================


	// ===== Games/ のゲームを並べる =====
	std::vector<Entry> List() {
		std::vector<Entry> entries;
		const fs::path games = FindGamesFolder();
		std::error_code ec;
		if (games.empty() || !fs::is_directory(games, ec)) { return entries; }
		for (const auto& dir : fs::directory_iterator(games, ec)) {
			if (!dir.is_directory() || !fs::is_regular_file(dir.path() / L"game.json", ec)) { continue; }
			// --- 名前とタイトル ---
			Entry entry;
			entry.name = ToUtf8(dir.path().filename());
			entry.folder = dir.path();
			entry.title = entry.name;
			std::ifstream file(dir.path() / L"game.json", std::ios::binary);
			const json config = json::parse(file, nullptr, false, true);
			if (config.is_object() && config.contains("title") && config["title"].is_string()) { entry.title = config["title"].get<std::string>(); }

			// --- C# のプロジェクトの名前 ---
			for (const auto& f : fs::directory_iterator(dir.path() / L"scripts", ec)) {
				if (f.path().extension() == L".csproj") { entry.scriptProject = ToUtf8(f.path().stem()); break; }
			}
			// csproj が無い（配ったフォルダ）: game.json の "scripts"、無ければ exe の隣に作ってある <名前>.Scripts.dll
			if (entry.scriptProject.empty()) {
				if (config.is_object() && config.contains("scripts") && config["scripts"].is_string()) {
					entry.scriptProject = config["scripts"].get<std::string>();
				} else {
					const std::wstring assembly = dir.path().filename().wstring() + L".Scripts";
					const fs::path exe = GetExecutableDirectory();
					if (fs::exists(exe / L"scripts" / (assembly + L".dll"), ec) || fs::exists(exe / L"game_scripts" / dir.path().filename() / (assembly + L".dll"), ec)) {
						entry.scriptProject = ToUtf8(fs::path(assembly));
					}
				}
			}
			entries.push_back(std::move(entry));
		}
		std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
		return entries;
	}

	// ===== 開くゲームを決める =====
	std::string Selected() {
		if (!g_selected.empty()) { return g_selected; }
		const std::vector<Entry> entries = List();
		// -game ＞ 前回 ＞ 最初の1つ
		const std::string& launch = GetLaunchOptions().game;
		if (!launch.empty()) {
			if (FindEntry(entries, launch)) { g_selected = launch; return g_selected; }
			ReportProblem("[Game] -game " + launch + ": no Games/" + launch + "/game.json\n");
		}
		if (const std::string last = ReadLastGame(); !last.empty() && FindEntry(entries, last)) {
			g_selected = last;
		} else if (!entries.empty()) {
			g_selected = entries.front().name;
		}
		return g_selected;
	}

	// ===== ゲームを選ぶ =====
	bool Select(const std::string& name) {
		if (!FindEntry(List(), name)) { return false; }
		g_selected = name;
		WriteLastGame(name);
		return true;
	}

	//=============================================================================
	// 新しいゲームを作る
	//=============================================================================


	// ===== 新しい名前を確かめる =====
	std::string ValidateNewName(const std::string& name) {
		if (name.empty()) { return "enter a name"; }
		if (!std::isalpha(static_cast<unsigned char>(name.front()))) { return "start with a letter (A-Z a-z)"; }
		for (unsigned char c : name) {
			if (!(std::isalnum(c) || c == '_')) { return "use only A-Z a-z 0-9 _ (it is also the C# namespace)"; }
		}
		const fs::path games = FindGamesFolder();
		if (games.empty()) { return "the Games folder was not found"; }
		std::error_code ec;
		if (fs::exists(games / FromUtf8(name), ec)) { return "Games/" + name + " already exists"; }
		return {};
	}

	// ===== ひな形からゲームのフォルダを作る =====
	bool Create(const std::string& name, std::string* error) {
		if (const std::string problem = ValidateNewName(name); !problem.empty()) { if (error) { *error = problem; } return false; }
		const fs::path folder = FindGamesFolder() / FromUtf8(name);

		// --- ゲームの目印 ---
		json config = json::object();
		config["title"] = name;
		config["startScene"] = "main";
		if (!WriteText(folder / L"game.json", config.dump(2) + "\n", error)) { return false; }

		// --- 基本のシーン（光・空・地面・カメラ）と、操作の割り当て ---
		if (!CopyTemplate("scene_basic.json", folder / L"resources" / L"scenes" / L"main.json", error)) { return false; }
		if (!CopyTemplate("input_default.json", folder / L"resources" / L"input" / L"default.json", error)) { return false; }

		// --- C# のプロジェクト ---
		// エンジンの C#（API）を相対パスで参照する
		std::error_code ec;
		const fs::path engineScripting = GetEngineRoot() / L"Scripting" / L"Managed" / L"EwanEngine.Scripting.csproj";
		std::string reference = ToUtf8(fs::relative(engineScripting, folder / L"scripts", ec));
		std::replace(reference.begin(), reference.end(), '/', '\\');
		const std::string csproj =
			"<Project Sdk=\"Microsoft.NET.Sdk\">\n"
			"  <!-- " + name + " の C# スクリプト。ビルドはエンジンがゲームを開くときに dotnet build でやります（Debug では保存すると入れ替え） -->\n"
			"  <PropertyGroup>\n"
			"    <TargetFramework>net10.0</TargetFramework>\n"
			"    <Nullable>enable</Nullable>\n"
			"    <ImplicitUsings>enable</ImplicitUsings>\n"
			"    <RootNamespace>" + name + "</RootNamespace>\n"
			"  </PropertyGroup>\n"
			"  <ItemGroup>\n"
			"    <ProjectReference Include=\"" + reference + "\" />\n"
			"  </ItemGroup>\n"
			"</Project>\n";
		if (!WriteText(folder / L"scripts" / FromUtf8(name + ".Scripts.csproj"), csproj, error)) { return false; }

		// --- 最初のスクリプト（書き方の見本。付けなければ何もしない） ---
		const std::string spinner =
			"using System.Numerics;\n"
			"using EwanEngine;\n"
			"\n"
			"namespace " + name + ";\n"
			"\n"
			"/// <summary>Y 軸のまわりに回り続ける（スクリプトの書き方の見本。エンティティに「+ 部品を足す → Spinner」で付く）</summary>\n"
			"public sealed class Spinner : Behaviour\n"
			"{\n"
			"    /// <summary>1秒に回る角度（public なのでインスペクタに出て、シーンに保存される）</summary>\n"
			"    public float degreesPerSecond = 90.0f;\n"
			"\n"
			"    public override void Update()\n"
			"    {\n"
			"        Transform t = Transform;\n"
			"        float angle = degreesPerSecond * MathF.PI / 180.0f * Time.DeltaTime;\n"
			"        t.Rotation = Rotations.Then(t.Rotation, Rotations.AxisAngle(Vector3.UnitY, angle));\n"
			"        Transform = t;\n"
			"    }\n"
			"}\n";
		if (!WriteText(folder / L"scripts" / L"Spinner.cs", spinner, error)) { return false; }

		Log("[Game] created Games/" + name + "\n");
		return true;
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== game.* の命令を載せる =====
	void RegisterRemoteCommands() {
		if (g_commandsRegistered) { return; }
		g_commandsRegistered = true;
		using Result = std::optional<json>;
		auto listJson = [] {
			json games = json::array();
			for (const Entry& e : List()) {
				games.push_back({ { "name", e.name }, { "title", e.title }, { "folder", ToUtf8(e.folder) }, { "scripts", e.scriptProject } });
			}
			return json{ { "selected", Selected() }, { "games", games } };
		};
		RemoteConsole::Register("game.list", "games under Games/ and the one that is open", [listJson](const json&, uint64_t) -> Result { return listJson(); });
		RemoteConsole::Register("game.open", "close this game and open another (unsaved changes are not asked). args: {name}", [listJson](const json& args, uint64_t) -> Result {
			const std::string name = args.at("name").get<std::string>();
			if (!Select(name)) { throw std::runtime_error("no game named " + name + " (Games/" + name + "/game.json)"); }
			RequestRestartGame();
			return listJson();
		});
		RemoteConsole::Register("game.new", "create Games/<name>/ from the template. args: {name, open?: bool} (open: switch to it)", [listJson](const json& args, uint64_t) -> Result {
			const std::string name = args.at("name").get<std::string>();
			std::string error;
			if (!Create(name, &error)) { throw std::runtime_error(error); }
			if (args.value("open", false)) {
				Select(name);
				RequestRestartGame();
			}
			return listJson();
		});
	}

	//=============================================================================
	// ゲームを作る
	//=============================================================================


	// ===== 選んだゲームの作り方 =====
	GameFactory Factory() {
		return []() -> std::unique_ptr<IGame> {
			RegisterRemoteCommands();
			const std::string name = Selected();
			const std::vector<Entry> entries = List();
			const Entry* entry = FindEntry(entries, name);
			if (!entry) {
				ReportProblem("[Game] no game to open (put a folder with game.json under Games/)\n");
			} else {
				WriteLastGame(name);
				Log("[Game] opening Games/" + name + "\n");
			}
			DataDrivenGame::Desc desc;
			desc.title = Widen(entry ? entry->title : std::string("EwanEngine"));
			desc.assetFolder = Widen(name);
			desc.scriptAssembly = entry ? Widen(entry->scriptProject) : std::wstring();
			return std::make_unique<DataDrivenGame>(std::move(desc));
		};
	}
}
