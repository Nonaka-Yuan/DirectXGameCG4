#include "PackageWindow.h"
#include "CommandPalette.h"
#include "RemoteConsole.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Framework/Application.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine::PackageWindow {

	namespace {
		namespace fs = std::filesystem;
		using nlohmann::json;
		using Clock = std::chrono::steady_clock;

		const char* const kConfigs[] = { "Debug", "Development", "Release" };
		const int kOwner = 0; // コマンドパレットの持ち主の目印

		std::string Utf8(const fs::path& path) {
			const std::u8string u8 = path.u8string();
			return std::string(u8.begin(), u8.end());
		}

		// ---- 子のプロセス（出力を裏の糸で読む。子の子までジョブに入れて、やめるとき・閉じるときに全部止める） ----
		struct Child {
			std::mutex mutex;
			std::string pending;   // まだ行に分けていない出力
			bool finished = false;
			DWORD exitCode = 0;
			HANDLE process = nullptr;
			HANDLE job = nullptr;
		};

		std::shared_ptr<Child> StartChild(const std::wstring& commandLine, const fs::path& cwd, std::string* error) {
			SECURITY_ATTRIBUTES inherit{ sizeof(inherit), nullptr, TRUE };
			HANDLE readPipe = nullptr, writePipe = nullptr;
			if (!CreatePipe(&readPipe, &writePipe, &inherit, 0)) { *error = "CreatePipe failed"; return nullptr; }
			SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
			HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

			STARTUPINFOW startup{ sizeof(startup) };
			startup.dwFlags = STARTF_USESTDHANDLES;
			startup.hStdInput = nul;
			startup.hStdOutput = writePipe;
			startup.hStdError = writePipe;
			PROCESS_INFORMATION info{};
			std::wstring command = commandLine;
			const std::wstring dir = cwd.wstring();
			const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
				nullptr, dir.c_str(), &startup, &info);
			CloseHandle(writePipe);
			if (nul != INVALID_HANDLE_VALUE) { CloseHandle(nul); }
			if (!ok) {
				CloseHandle(readPipe);
				*error = "cannot start: " + ConvertString(commandLine) + " (error " + std::to_string(GetLastError()) + ")";
				return nullptr;
			}

			auto child = std::make_shared<Child>();
			child->process = info.hProcess;
			child->job = CreateJobObjectW(nullptr, nullptr);
			if (child->job) {
				JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
				limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
				SetInformationJobObject(child->job, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
				AssignProcessToJobObject(child->job, info.hProcess);
			}
			ResumeThread(info.hThread);
			CloseHandle(info.hThread);

			// 読む糸は Child を持ったまま切り離す（エディタを閉じるときに待たない。ジョブのハンドルはプロセスの終わりで閉じ、子も止まる）
			std::thread([child, readPipe] {
				char buffer[4096];
				DWORD got = 0;
				while (ReadFile(readPipe, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
					std::lock_guard lock(child->mutex);
					child->pending.append(buffer, got);
				}
				CloseHandle(readPipe);
				WaitForSingleObject(child->process, INFINITE);
				DWORD code = 1;
				GetExitCodeProcess(child->process, &code);
				std::lock_guard lock(child->mutex);
				child->exitCode = code;
				child->finished = true;
			}).detach();
			return child;
		}

		/// <summary>たまった出力を行に分けて足す。終わっていれば true</summary>
		bool Drain(Child& child, std::vector<std::string>& lines, DWORD* exitCode) {
			std::lock_guard lock(child.mutex);
			size_t start = 0;
			for (size_t newline; (newline = child.pending.find('\n', start)) != std::string::npos; start = newline + 1) {
				std::string line = child.pending.substr(start, newline - start);
				if (!line.empty() && line.back() == '\r') { line.pop_back(); }
				lines.push_back(std::move(line));
			}
			child.pending.erase(0, start);
			if (!child.finished) { return false; }
			if (!child.pending.empty()) { lines.push_back(child.pending); child.pending.clear(); }
			if (exitCode) { *exitCode = child.exitCode; }
			return true;
		}

		// ---- 状態 ----
		enum class State { Idle, Running, Succeeded, Failed, Canceled };
		const char* StateName(State s) {
			switch (s) {
			case State::Running: return "running";
			case State::Succeeded: return "succeeded";
			case State::Failed: return "failed";
			case State::Canceled: return "canceled";
			default: return "idle";
			}
		}

		struct Options {
			std::string game;
			std::string config = "Debug";
			bool build = false;
			bool smoke = true;
			bool project = true;
			bool pdb = false;
			bool layout = true;
		};

		bool g_visible = false;
		Options g_options;
		State g_state = State::Idle;
		std::shared_ptr<Child> g_child;
		std::vector<std::string> g_lines;
		std::string g_step;           // いまの段（package.mjs の "[package] " の行）
		std::string g_ranGame, g_ranConfig;
		Clock::time_point g_started, g_ended;
		DWORD g_exitCode = 0;
		bool g_scrollToEnd = false;

		// git の変更（作る前に見せる。入らない物があると知らせる）
		std::shared_ptr<Child> g_gitChild;
		std::vector<std::string> g_gitLines;
		std::optional<std::vector<std::string>> g_dirty;

		fs::path RepoRoot() { return (GetEngineRoot() / L".." / L"..").lexically_normal(); }
		fs::path Script() { return RepoRoot() / L"project" / L"tools" / L"package" / L"package.mjs"; }
		fs::path BuiltExe(const std::string& config) {
			return RepoRoot() / L"generated" / L"outputs" / L"EwanEditor" / ConvertString(config) / L"EwanEditor.exe";
		}
		fs::path OutDir(const std::string& game, const std::string& config) {
			return RepoRoot() / L"generated" / L"package" / ConvertString(game + "_" + config);
		}
		/// <summary>この exe の構成（exe のフォルダの名前）</summary>
		std::string RunningConfig() { return ConvertString(GetExecutableDirectory().filename().wstring()); }

		std::wstring FindOnPath(const wchar_t* exe) {
			wchar_t found[MAX_PATH]{};
			return SearchPathW(nullptr, exe, nullptr, MAX_PATH, found, nullptr) ? std::wstring(found) : std::wstring();
		}

		/// <summary>使えないわけ（使えれば空）</summary>
		std::string Unavailable() {
			std::error_code ec;
			if (!fs::exists(Script(), ec)) { return "package.mjs がありません（リポジトリの中の exe でだけ使えます）: " + Utf8(Script()); }
			if (FindOnPath(L"node.exe").empty()) { return "node（Node.js）が見つかりません。入れて PATH に通してください"; }
			return {};
		}

		std::vector<std::string> ListGames() {
			std::vector<std::string> games;
			std::error_code ec;
			const fs::path folder = FindGamesFolder();
			if (folder.empty()) { return games; }
			for (const fs::directory_entry& entry : fs::directory_iterator(folder, ec)) {
				if (entry.is_directory(ec) && fs::exists(entry.path() / L"game.json", ec)) { games.push_back(Utf8(entry.path().filename())); }
			}
			return games;
		}

		void CheckGit() {
			if (g_gitChild) { return; }
			const std::wstring git = FindOnPath(L"git.exe");
			if (git.empty()) { g_dirty.reset(); return; }
			std::string error;
			g_gitLines.clear();
			g_gitChild = StartChild(L"\"" + git + L"\" status --porcelain", RepoRoot(), &error);
		}

		/// <summary>子の出力を受け取る（Draw と窓口の命令から）</summary>
		void Poll() {
			if (g_gitChild) {
				DWORD code = 0;
				if (Drain(*g_gitChild, g_gitLines, &code)) {
					g_gitChild.reset();
					std::vector<std::string> files;
					for (const std::string& line : g_gitLines) { if (line.size() > 3) { files.push_back(line.substr(3)); } }
					g_dirty = code == 0 ? std::optional(files) : std::nullopt;
				}
			}
			if (!g_child) { return; }
			const size_t before = g_lines.size();
			DWORD code = 0;
			const bool done = Drain(*g_child, g_lines, &code);
			for (size_t i = before; i < g_lines.size(); ++i) {
				// "[package] 段" の行（字下げの無い物）を今の段として出す
				if (g_lines[i].starts_with("[package] ") && !g_lines[i].starts_with("[package]   ")) { g_step = g_lines[i].substr(10); }
			}
			if (g_lines.size() != before) { g_scrollToEnd = true; }
			if (!done) { return; }
			if (g_child->job) { CloseHandle(g_child->job); }
			CloseHandle(g_child->process);
			g_child.reset();
			g_ended = Clock::now();
			g_exitCode = code;
			if (g_state == State::Running) { g_state = code == 0 ? State::Succeeded : State::Failed; }
			Log("[Package] " + std::string(StateName(g_state)) + " (exit " + std::to_string(code) + ")\n");
			CheckGit();
		}

		// ---- タイトルバーの文字（game.json の "title"） ----
		fs::path GameJson(const std::string& game) {
			const fs::path folder = FindGamesFolder();
			return folder.empty() ? fs::path() : folder / ConvertString(game) / L"game.json";
		}

		json ReadGameJson(const std::string& game) {
			std::ifstream file(GameJson(game), std::ios::binary);
			if (!file) { return json::object(); }
			json config = json::parse(file, nullptr, false);
			return config.is_object() ? config : json::object();
		}

		std::string ReadTitle(const std::string& game) {
			const json config = ReadGameJson(game);
			return config.contains("title") && config["title"].is_string() ? config["title"].get<std::string>() : game;
		}

		/// <summary>game.json の "title" を書き換える。今のゲームなら、タイトルバーへもすぐ映す</summary>
		bool WriteTitle(const std::string& game, const std::string& title, std::string* error) {
			if (title.empty()) { *error = "title is empty"; return false; }
			const fs::path path = GameJson(game);
			std::error_code ec;
			if (path.empty() || !fs::exists(path, ec)) { *error = "no game.json for " + game; return false; }
			json config = ReadGameJson(game);
			config["title"] = title;
			std::ofstream file(path, std::ios::binary | std::ios::trunc);
			if (!file) { *error = "cannot write " + Utf8(path); return false; }
			file << config.dump(2) << "\n";
			if (game == Utf8(GetGameRoot().filename())) { SetWindowTitle(ConvertString(title)); }
			Log("[Package] title of " + game + ": " + title + "\n");
			return true;
		}

		bool StartPackage(const Options& options, std::string* error) {
			if (g_child) { *error = "already running"; return false; }
			if (const std::string why = Unavailable(); !why.empty()) { *error = why; return false; }
			if (options.game.empty()) { *error = "no game"; return false; }
			if (std::find(std::begin(kConfigs), std::end(kConfigs), options.config) == std::end(kConfigs)) { *error = "unknown config: " + options.config; return false; }
			if (options.build && options.config == RunningConfig()) {
				*error = options.config + " is the running editor (its exe is in use, it cannot be rebuilt)";
				return false;
			}
			std::wstring command = L"\"" + FindOnPath(L"node.exe") + L"\" \"" + Script().wstring() + L"\""
				+ L" --game \"" + ConvertString(options.game) + L"\" --config " + ConvertString(options.config);
			if (options.build) { command += L" --build"; }
			if (!options.smoke) { command += L" --no-smoke"; }
			if (!options.project) { command += L" --no-project"; }
			if (options.pdb) { command += L" --pdb"; }
			if (options.layout) {
				command += L" --layout";
#ifdef USE_IMGUI
				// 今のゲームなら、今の配置を書き出してから写す（ImGui は数秒おきにしか書かない）
				if (options.game == Utf8(GetGameRoot().filename()) && ImGui::GetCurrentContext()) { ImGui::SaveIniSettingsToDisk("imgui.ini"); }
#endif
			}
			std::shared_ptr<Child> child = StartChild(command, RepoRoot(), error);
			if (!child) { return false; }
			g_child = child;
			g_state = State::Running;
			g_lines.clear();
			g_lines.push_back("> " + ConvertString(command));
			g_step = "始める";
			g_ranGame = options.game;
			g_ranConfig = options.config;
			g_started = Clock::now();
			Log("[Package] " + ConvertString(command) + "\n");
			return true;
		}

		void Cancel() {
			if (!g_child) { return; }
			g_state = State::Canceled;
			if (g_child->job) { TerminateJobObject(g_child->job, 1); } else { TerminateProcess(g_child->process, 1); }
		}

		double Seconds() {
			const Clock::time_point end = g_state == State::Running ? Clock::now() : g_ended;
			return std::chrono::duration<double>(end - g_started).count();
		}

		void OpenInShell(const fs::path& path) {
			const HINSTANCE result = ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			if (reinterpret_cast<INT_PTR>(result) <= 32) { Log("[Package] cannot open " + Utf8(path) + "\n"); }
		}

		std::string FileTime(const fs::path& path) {
			std::error_code ec;
			const fs::file_time_type time = fs::last_write_time(path, ec);
			if (ec) { return {}; }
			const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::clock_cast<std::chrono::system_clock>(time));
			std::tm local{};
			localtime_s(&local, &t);
			char text[32];
			std::strftime(text, sizeof(text), "%m/%d %H:%M", &local);
			return text;
		}

		void EnsureDefaults() {
			if (g_options.game.empty()) { g_options.game = Utf8(GetGameRoot().filename()); }
			static bool configSet = false;
			if (!configSet) {
				configSet = true;
				const std::string running = RunningConfig();
				if (std::find(std::begin(kConfigs), std::end(kConfigs), running) != std::end(kConfigs)) { g_options.config = running; }
			}
		}

		json Status(int lineCount) {
			Poll();
			json lines = json::array();
			const size_t from = g_lines.size() > static_cast<size_t>(lineCount) ? g_lines.size() - lineCount : 0;
			for (size_t i = from; i < g_lines.size(); ++i) { lines.push_back(g_lines[i]); }
			json result = {
				{ "state", StateName(g_state) }, { "step", g_step }, { "visible", g_visible },
				{ "seconds", g_state == State::Idle ? 0.0 : Seconds() }, { "lines", lines },
				{ "available", Unavailable().empty() }, { "unavailable", Unavailable() },
				{ "options", { { "game", g_options.game }, { "config", g_options.config }, { "build", g_options.build },
					{ "smoke", g_options.smoke }, { "project", g_options.project }, { "pdb", g_options.pdb }, { "layout", g_options.layout } } },
			};
			if (g_state != State::Idle && g_state != State::Running) { result["exitCode"] = g_exitCode; }
			if (!g_ranGame.empty()) { result["out"] = Utf8(OutDir(g_ranGame, g_ranConfig)); }
			if (g_dirty) { result["uncommitted"] = g_dirty->size(); }
			return result;
		}

#ifdef USE_IMGUI
		const ImVec4 kRed(1.0f, 0.45f, 0.4f, 1.0f);
		const ImVec4 kYellow(1.0f, 0.8f, 0.3f, 1.0f);
		const ImVec4 kGreen(0.45f, 0.9f, 0.5f, 1.0f);

		void DrawLog() {
			ImGui::BeginChild("##PackageLog", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
			const bool atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f;
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(g_lines.size()));
			while (clipper.Step()) {
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
					const std::string& line = g_lines[i];
					if (line.find("ERROR") != std::string::npos || line.find("error") != std::string::npos) {
						ImGui::TextColored(kRed, "%s", line.c_str());
					} else if (line.find("注意") != std::string::npos || line.find("warning") != std::string::npos) {
						ImGui::TextColored(kYellow, "%s", line.c_str());
					} else if (line.starts_with("[package]")) {
						ImGui::TextUnformatted(line.c_str());
					} else {
						ImGui::TextDisabled("%s", line.c_str());
					}
				}
			}
			// 下にいたときだけ追いかける（上を読んでいる間は動かさない）
			if (g_scrollToEnd && atEnd) { ImGui::SetScrollHereY(1.0f); }
			g_scrollToEnd = false;
			ImGui::EndChild();
		}
#endif
	}

	void Open() {
		g_visible = true;
		EnsureDefaults();
		CheckGit();
	}

	void Initialize() {
		CommandPalette::Register(&kOwner, {
			.id = "package.open", .label = "配布物を作る...", .category = "ファイル",
			.run = [] { Open(); },
		});

		using Result = std::optional<json>;
		RemoteConsole::Register("package.show", "the window that makes the distributable (generated/package). args: {visible?: bool} (omit to read)",
			[](const json& args, uint64_t) -> Result {
				if (args.contains("visible")) {
					if (args["visible"].get<bool>()) { Open(); } else { g_visible = false; }
				}
				return json{ { "visible", g_visible } };
			});
		RemoteConsole::Register("package.run",
			"make the distributable with project/tools/package/package.mjs (runs in the background; read package.status). "
			"args: {game?, config?: Debug|Development|Release, build?: bool, smoke?: bool, project?: bool, pdb?: bool, layout?: bool} (omitted = the window's choice)",
			[](const json& args, uint64_t) -> Result {
				EnsureDefaults();
				Options options = g_options;
				options.game = args.value("game", options.game);
				options.config = args.value("config", options.config);
				options.build = args.value("build", options.build);
				options.smoke = args.value("smoke", options.smoke);
				options.project = args.value("project", options.project);
				options.pdb = args.value("pdb", options.pdb);
				options.layout = args.value("layout", options.layout);
				std::string error;
				if (!StartPackage(options, &error)) { throw std::runtime_error(error); }
				g_options = options;
				return json{ { "started", true }, { "out", Utf8(OutDir(options.game, options.config)) } };
			});
		RemoteConsole::Register("package.title", "the window title bar text (game.json \"title\"; the current game's window changes at once). args: {game?, title?} (omit title to read)",
			[](const json& args, uint64_t) -> Result {
				EnsureDefaults();
				const std::string game = args.value("game", Utf8(GetGameRoot().filename()));
				if (args.contains("title")) {
					std::string error;
					if (!WriteTitle(game, args["title"].get<std::string>(), &error)) { throw std::runtime_error(error); }
				}
				return json{ { "game", game }, { "title", ReadTitle(game) } };
			});
		RemoteConsole::Register("package.status", "state of the distributable being made (idle / running / succeeded / failed / canceled), step, last lines. args: {lines?: 40}",
			[](const json& args, uint64_t) -> Result { return Status(args.value("lines", 40)); });
		RemoteConsole::Register("package.cancel", "stop making the distributable (also stops the build and the smoke test it started)",
			[](const json&, uint64_t) -> Result {
				const bool running = g_child != nullptr;
				Cancel();
				return json{ { "canceled", running } };
			});
	}

	void Draw() {
		Poll();
#ifdef USE_IMGUI
		if (!g_visible) { return; }
		EnsureDefaults();
		ImGui::SetNextWindowSize(ImVec2(780, 640), ImGuiCond_FirstUseEver);
		bool open = true;
		if (!ImGui::Begin("配布物を作る###Package", &open)) {
			ImGui::End();
			g_visible = open;
			return;
		}
		g_visible = open;

		// 使えるか（node を PATH から探す）は、窓が出たときだけ確かめる
		static std::string why;
		if (ImGui::IsWindowAppearing()) { why = Unavailable(); }
		if (!why.empty()) {
			ImGui::TextColored(kRed, "使えません");
			ImGui::TextWrapped("%s", why.c_str());
			ImGui::End();
			return;
		}

		const bool running = g_child != nullptr;
		ImGui::BeginDisabled(running);

		// ---- 何を作る ----
		ImGui::SeparatorText("何を作る");
		static std::vector<std::string> games;
		if (ImGui::IsWindowAppearing() || games.empty()) { games = ListGames(); }
		ImGui::SetNextItemWidth(220.0f);
		if (ImGui::BeginCombo("ゲーム", g_options.game.c_str())) {
			for (const std::string& game : games) {
				if (ImGui::Selectable(game.c_str(), game == g_options.game)) { g_options.game = game; }
			}
			ImGui::EndCombo();
		}

		// タイトルバーの文字（選んだゲームの game.json の "title"）。ゲームを変えたら読み直す
		static std::string titleGame;
		static char titleBuffer[256] = {};
		static std::string savedTitle;
		if (titleGame != g_options.game || ImGui::IsWindowAppearing()) {
			titleGame = g_options.game;
			savedTitle = ReadTitle(titleGame);
			strncpy_s(titleBuffer, savedTitle.c_str(), _TRUNCATE);
		}
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputText("タイトルバーの文字", titleBuffer, sizeof(titleBuffer));
		ImGui::SetItemTooltip("窓の上に出る文字。game.json の \"title\" に書きます（配布物にもそのまま入ります）");
		ImGui::SameLine();
		ImGui::BeginDisabled(savedTitle == titleBuffer || titleBuffer[0] == '\0');
		if (ImGui::Button("決める")) {
			std::string error;
			if (WriteTitle(titleGame, titleBuffer, &error)) { savedTitle = titleBuffer; } else { Log("[Package] " + error + "\n"); }
		}
		ImGui::EndDisabled();

		const std::string runningConfig = RunningConfig();
		ImGui::TextUnformatted("構成");
		for (const char* config : kConfigs) {
			ImGui::SameLine();
			if (ImGui::RadioButton(config, g_options.config == config)) { g_options.config = config; }
		}
		ImGui::SetItemTooltip("Debug はエディタ付き（ImGui あり）。Release は窓口と画面の取り込みが無いので、起動テストは問題の数だけを見ます");
		const bool isRunningConfig = g_options.config == runningConfig;
		if (isRunningConfig) { g_options.build = false; }

		std::error_code ec;
		const fs::path exe = BuiltExe(g_options.config);
		const bool haveExe = fs::exists(exe, ec);
		ImGui::Indent();
		if (haveExe) {
			ImGui::TextDisabled("ビルドした exe: %s%s", FileTime(exe).c_str(), isRunningConfig ? "（いま動いているエディタ）" : "");
		} else {
			ImGui::TextColored(g_options.build ? kYellow : kRed, "%s の exe がまだありません%s", g_options.config.c_str(),
				g_options.build ? "（先にビルドします）" : "。「先にビルドする」を入れてください");
		}
		ImGui::Unindent();

		// ---- 選ぶこと ----
		ImGui::SeparatorText("入れる物");
		ImGui::BeginDisabled(isRunningConfig);
		ImGui::Checkbox("先にビルドする", &g_options.build);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip(isRunningConfig
			? "いま動いているエディタと同じ構成は、exe を使っているのでビルドできません（Visual Studio でビルドしてから作ります）"
			: "MSBuild で EwanEditor をこの構成でビルドしてから作ります");
		ImGui::Checkbox("起動テストをする", &g_options.smoke);
		ImGui::SetItemTooltip("できた exe/ を、PC の .NET SDK を見えなくして起動し、同梱の .NET で C# が読めるか・問題が 0 かを確かめます");
		ImGui::Checkbox("project/（ビルドできるソース）も作る", &g_options.project);
		ImGui::SetItemTooltip("git に入っている物だけ（git archive）。Live++・generated/・ログは入りません");
		ImGui::Checkbox("pdb も入れる", &g_options.pdb);
		ImGui::SetItemTooltip("落ちたときに調べる用。exe の pdb だけで約 180 MB 増えます");
		ImGui::BeginDisabled(g_options.config == "Release");
		ImGui::Checkbox("今のパネルの配置を入れる", &g_options.layout);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("ゲームのフォルダの imgui.ini（パネルの並び・開いているか・文字の大きさ）を写します。\n"
			"入れないと、配った先はエンジンのテンプレの配置で始まります。Release はエディタが無いので入れません");

		ImGui::EndDisabled();

		// ---- 気をつけること ----
		const fs::path out = OutDir(g_options.game, g_options.config);
		ImGui::TextDisabled("出力: %s", Utf8(out).c_str());
		if (g_gitChild) {
			ImGui::TextDisabled("git の変更を確かめています...");
		} else if (g_dirty && !g_dirty->empty()) {
			ImGui::TextColored(kYellow, "コミットしていない変更が %zu 個あります（素材とソースは git に入っている物だけ写すので、入りません）", g_dirty->size());
			if (ImGui::BeginItemTooltip()) {
				const size_t shown = (std::min)(g_dirty->size(), size_t(20));
				for (size_t i = 0; i < shown; ++i) { ImGui::TextUnformatted((*g_dirty)[i].c_str()); }
				if (g_dirty->size() > shown) { ImGui::TextDisabled("ほか %zu 個", g_dirty->size() - shown); }
				ImGui::EndTooltip();
			}
		} else if (g_dirty) {
			ImGui::TextColored(kGreen, "コミットしていない変更はありません");
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(g_gitChild != nullptr);
		if (ImGui::SmallButton("確かめ直す")) { CheckGit(); }
		ImGui::EndDisabled();

		// ---- 押す ----
		ImGui::Spacing();
		ImGui::BeginDisabled(running || (!haveExe && !g_options.build));
		if (ImGui::Button("作る", ImVec2(120, 0))) {
			std::string error;
			if (!StartPackage(g_options, &error)) {
				g_lines = { "[package] ERROR: " + error };
				g_state = State::Failed;
			}
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!running);
		if (ImGui::Button("やめる")) { Cancel(); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!fs::exists(out, ec));
		if (ImGui::Button("フォルダを開く")) { OpenInShell(out); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		const fs::path picture = out / L"package_smoke.png";
		ImGui::BeginDisabled(!fs::exists(picture, ec));
		if (ImGui::Button("起動テストの絵")) { OpenInShell(picture); }
		ImGui::EndDisabled();

		// ---- 流れ ----
		switch (g_state) {
		case State::Running:
			ImGui::Text("%c 作っています（%.0f 秒）: %s", "|/-\\"[static_cast<int>(ImGui::GetTime() * 8.0) & 3], Seconds(), g_step.c_str());
			break;
		case State::Succeeded:
			ImGui::TextColored(kGreen, "できました（%s_%s・%.0f 秒）。exe/ と project/ に ReadMe を足して zip にしてください",
				g_ranGame.c_str(), g_ranConfig.c_str(), Seconds());
			break;
		case State::Failed:
			ImGui::TextColored(kRed, "失敗しました（終了コード %lu）。下の赤い行を見てください", g_exitCode);
			break;
		case State::Canceled:
			ImGui::TextColored(kYellow, "やめました（出力のフォルダは途中のままです）");
			break;
		default:
			ImGui::TextDisabled("「作る」で始めます。数分かかります（.NET と project/ の写しが大きいため）");
			break;
		}
		DrawLog();
		ImGui::End();
#endif
	}
}
