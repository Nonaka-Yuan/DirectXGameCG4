#include "CppScripts.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <optional>
#include <vector>

#include <Windows.h>

#include "Base/AssetPath.h"
#include "Base/Logger.h"

namespace fs = std::filesystem;
using namespace EwanEngine::ScriptInterop;

namespace EwanEngine::CppScripts {

	namespace {
		//=============================================================================
		// 内部の状態
		//=============================================================================


		struct State {
			std::wstring name;
			fs::path sourceDir;
			fs::path project;   // 無ければ空（配ったフォルダ。ビルドも見張りもしない）
			fs::path outputDir;
			fs::path dll;

			// --- 見張り ---
			std::string seen;     // 最後に見たソースの目印
			std::string building; // 今ビルドしているソースの目印
			int framesUntilCheck = 0;
			int settleFrames = -1; // 変わってからビルドを始めるまで待つ残り（保存が何回か続くことがある）

			// --- ビルド ---
			HANDLE process = nullptr;
			std::wstring pdbName;
			Status status = Status::None;
			std::string lastError;
		};
		State g_state;
		HMODULE g_module = nullptr;
		int g_loadCount = 0; // 読んだ回数（写しの名前を毎回変える）

		constexpr int kCheckIntervalFrames = 30;        // 見張りの間隔（更新の回数）
		constexpr int kSettleFrames = 15;               // 変わってからビルドを始めるまで待つ回数
		constexpr DWORD kOpenBuildTimeoutMs = 5 * 60 * 1000;

		// ===== パスを UTF-8 の文字列に =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		//=============================================================================
		// ソースの目印
		//=============================================================================


		// ===== フォルダの中のソースを足す =====
		void AddSources(const fs::path& dir, std::vector<std::string>& lines) {
			std::error_code ec;
			for (auto it = fs::recursive_directory_iterator(dir, ec);
				!ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
				if (it->is_directory(ec)) {
					const std::wstring name = it->path().filename().wstring();
					if (name == L"bin" || name == L"obj" || name == L".vs") { it.disable_recursion_pending(); }
					continue;
				}
				const std::wstring ext = it->path().extension().wstring();
				if (ext != L".cpp" && ext != L".h" && ext != L".vcxproj" && ext != L".props") { continue; }
				std::error_code timeError;
				const auto time = it->last_write_time(timeError).time_since_epoch().count();
				lines.push_back(ToUtf8(it->path()) + " " + std::to_string(time));
			}
		}

		/// <summary>
		/// ビルドに入るファイルの名前と時刻を全部並べた文字列。前と違えば作り直す。
		/// いちばん新しい時刻だけを見ると、ファイルを消した・古い版に戻したのを見落とすため、全部を比べる
		/// </summary>
		std::string SourceSignature() {
			std::vector<std::string> lines;
			AddSources(g_state.sourceDir, lines);
			AddSources(GetEngineRoot() / L"Scripting" / L"Cpp", lines);
			// 表の形と計算は DLL にも入るので、変わったら作り直す
			for (const fs::path& file : { GetEngineRoot() / L"Scripting" / L"ScriptInterop.h", GetEngineRoot() / L"Math" / L"MyMath.h", GetEngineRoot() / L"Math" / L"MyMath.cpp" }) {
				std::error_code ec;
				lines.push_back(ToUtf8(file) + " " + std::to_string(fs::last_write_time(file, ec).time_since_epoch().count()));
			}
			std::sort(lines.begin(), lines.end());
			std::string text;
			for (const std::string& line : lines) { text += line + "\n"; }
			return text;
		}

		fs::path SignatureFile() { return g_state.outputDir / L"sources.txt"; }

		/// <summary>MSBuild が書く所。通った物だけを outputDir へ写す（リンクに失敗すると、リンカは前の DLL を消してしまうため）</summary>
		fs::path BuildDir() { return g_state.outputDir / L"build"; }

		// ===== ファイルの中身を全部読む =====
		std::string ReadText(const fs::path& path) {
			std::ifstream file(path, std::ios::binary);
			return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		}

		//=============================================================================
		// ビルド
		//=============================================================================


		// ===== 窓を出さずに起動する =====
		/// <summary>output があれば、標準出力をそのファイルへ書く。起動できなければ nullptr</summary>
		HANDLE StartProcess(std::wstring command, const fs::path& output = {}) {
			STARTUPINFOW startup{ sizeof(STARTUPINFOW) };
			HANDLE file = INVALID_HANDLE_VALUE;
			if (!output.empty()) {
				SECURITY_ATTRIBUTES inherit{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
				file = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				if (file == INVALID_HANDLE_VALUE) { return nullptr; }
				startup.dwFlags = STARTF_USESTDHANDLES;
				startup.hStdOutput = file;
				startup.hStdError = file;
			}
			PROCESS_INFORMATION info{};
			const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, output.empty() ? FALSE : TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info);
			if (file != INVALID_HANDLE_VALUE) { CloseHandle(file); }
			if (!started) { return nullptr; }
			CloseHandle(info.hThread);
			return info.hProcess;
		}

		// ===== MSBuild を探す =====
		/// <summary>C++ の道具が入った Visual Studio の MSBuild.exe。無ければ空。探すのは1プロセスに1回</summary>
		const fs::path& FindMSBuild() {
			static std::optional<fs::path> found;
			if (found) { return *found; }
			found.emplace();

			// vswhere は Visual Studio の場所を答える小さな道具。Visual Studio を入れると、いつもこの場所に入る
			std::array<wchar_t, MAX_PATH> programFiles{};
			if (GetEnvironmentVariableW(L"ProgramFiles(x86)", programFiles.data(), static_cast<DWORD>(programFiles.size())) == 0) { return *found; }
			const fs::path vswhere = fs::path(programFiles.data()) / L"Microsoft Visual Studio" / L"Installer" / L"vswhere.exe";
			std::error_code ec;
			if (!fs::exists(vswhere, ec)) { return *found; }

			const fs::path answer = g_state.outputDir / L"msbuild_path.txt";
			const HANDLE process = StartProcess(L"\"" + vswhere.wstring()
				+ L"\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find MSBuild\\**\\Bin\\amd64\\MSBuild.exe -utf8", answer);
			if (!process) { return *found; }
			WaitForSingleObject(process, 30 * 1000);
			CloseHandle(process);
			std::string line = ReadText(answer);
			line.resize((std::min)(line.size(), line.find_first_of("\r\n")));
			if (!line.empty()) { found = fs::path(std::u8string(line.begin(), line.end())); }
			return *found;
		}

		// ===== ビルドを始める =====
		bool StartBuild() {
			std::error_code ec;
			fs::create_directories(BuildDir(), ec);
			g_state.building = SourceSignature();
			g_state.seen = g_state.building;

			const fs::path& msbuild = FindMSBuild();
			if (msbuild.empty()) {
				g_state.status = Status::Failed;
				g_state.lastError = "Visual Studio with the C++ tools was not found on this PC";
				return false;
			}
#if defined(_DEBUG)
			const std::wstring configuration = L"Debug";
#elif defined(NDEBUG)
			const std::wstring configuration = L"Release";
#else
			const std::wstring configuration = L"Development";
#endif
			// pdb の名前はビルドごとに変える（デバッガが前の pdb を掴んでいてもリンクできるように）
			g_state.pdbName = g_state.name + L"_" + std::to_wstring(GetTickCount64());
			// -nr:false: 終わった後に MSBuild を残さない。ログは UTF-8 のファイルへ（標準出力だと日本語の Windows で文字化けする）
			const std::wstring command = L"\"" + msbuild.wstring() + L"\" \"" + g_state.project.wstring() + L"\" -nologo -nr:false -noConsoleLogger"
				L" -p:Configuration=" + configuration + L" -p:Platform=x64"
				L" \"-p:EwanScriptOutDir=" + BuildDir().wstring() + L"\" -p:EwanScriptPdbName=" + g_state.pdbName
				+ L" \"-flp:LogFile=" + (g_state.outputDir / L"build.log").wstring() + L";Verbosity=minimal;Encoding=UTF-8\"";
			g_state.process = StartProcess(command);
			if (!g_state.process) {
				g_state.status = Status::Failed;
				g_state.lastError = "cannot start MSBuild";
				return false;
			}
			g_state.status = Status::Building;
			return true;
		}

		// ===== ログの最初のエラー =====
		/// <summary>エラーの行を全部エンジンのログに出し、最初の1つを返す</summary>
		std::string FirstErrorLine() {
			const fs::path log = g_state.outputDir / L"build.log";
			std::ifstream file(log);
			std::string line;
			std::vector<std::string> errors;
			while (std::getline(file, line)) {
				// "ファイル(行,桁): error C2065: ..." か "...: fatal error LNK1120: ..."。後ろの [プロジェクト] は要らない
				if (line.find(": error ") == std::string::npos && line.find(": fatal error ") == std::string::npos) { continue; }
				if (const size_t project = line.rfind(" ["); project != std::string::npos) { line.resize(project); }
				line.erase(0, line.find_first_not_of(" \t"));
				if (std::find(errors.begin(), errors.end(), line) != errors.end()) { continue; }
				errors.push_back(line);
				Log("[Script] " + line + "\n");
			}
			return errors.empty() ? "build failed (see " + ToUtf8(log) + ")" : errors.front();
		}

		// ===== ビルドの後片付け =====
		/// <summary>終わったビルドの結果を受け取る。通ったら true</summary>
		bool FinishBuild() {
			DWORD exitCode = 1;
			GetExitCodeProcess(g_state.process, &exitCode);
			CloseHandle(g_state.process);
			g_state.process = nullptr;

			std::error_code ec;
			if (exitCode != 0) {
				g_state.status = Status::Failed;
				g_state.lastError = FirstErrorLine();
				return false;
			}
			if (!fs::copy_file(BuildDir() / g_state.dll.filename(), g_state.dll, fs::copy_options::overwrite_existing, ec)) {
				g_state.status = Status::Failed;
				g_state.lastError = "built but cannot write " + ToUtf8(g_state.dll);
				return false;
			}
			std::ofstream(SignatureFile(), std::ios::binary) << g_state.building;
			// 前の pdb を片付ける（デバッガが掴んでいる物は消えずに残る。次に片付く）
			for (const auto& entry : fs::directory_iterator(BuildDir(), ec)) {
				if (entry.path().extension() == L".pdb" && entry.path().stem() != g_state.pdbName) {
					std::error_code removeError;
					fs::remove(entry.path(), removeError);
				}
			}
			g_state.status = Status::Watching;
			g_state.lastError.clear();
			return true;
		}
	}

	//=============================================================================
	// ゲームを開く・閉じる
	//=============================================================================


	// ===== 開く（要ればビルドして待つ） =====
	bool Open(const fs::path& sourceDir, const std::wstring& name, const fs::path& outputDir) {
		Close();
		g_state.name = name;
		g_state.sourceDir = sourceDir;
		g_state.outputDir = outputDir;
		g_state.dll = outputDir / (name + L".dll");
		std::error_code ec;
		const bool haveOld = fs::exists(g_state.dll, ec);
		const fs::path project = sourceDir / (name + L".vcxproj");
		if (!fs::exists(project, ec)) { return haveOld; }
		g_state.project = project;

		// --- 作ってある DLL が今のソースの物なら、そのまま ---
		g_state.seen = SourceSignature();
		if (haveOld && ReadText(SignatureFile()) == g_state.seen) {
			g_state.status = Status::Watching;
			return true;
		}

		// --- ビルドして終わるのを待つ ---
		Log("[Script] building the C++ scripts (" + ToUtf8(project.filename()) + ")...\n");
		if (StartBuild()) {
			if (WaitForSingleObject(g_state.process, kOpenBuildTimeoutMs) != WAIT_OBJECT_0) { TerminateProcess(g_state.process, 1); }
			if (FinishBuild()) { return true; }
		}
		// 書き間違いなど。前に作った DLL があれば、それで動かし続ける（ゲームが丸ごと止まらないように）
		ReportProblem("[Script] the C++ scripts did not build: " + g_state.lastError + (haveOld ? " (running the scripts built before)" : "") + "\n");
		return haveOld;
	}

	// ===== 閉じる =====
	void Close() {
		Unload();
		// 走っているビルドは終わるのを待たずに手放す（結果は使わない）
		if (g_state.process) { CloseHandle(g_state.process); }
		g_state = State{};
	}

	// ===== 読める DLL があるか =====
	bool HasDll() {
		std::error_code ec;
		return !g_state.dll.empty() && fs::exists(g_state.dll, ec);
	}

	//=============================================================================
	// 見張りとビルド
	//=============================================================================


	// ===== 見張り（更新の頭） =====
	bool Update() {
#ifdef NDEBUG
		return false; // 製品では見張らない
#else
		if (g_state.project.empty()) { return false; }

		// --- 書き換えを見つける（毎フレームは重いので間引く） ---
		if (--g_state.framesUntilCheck <= 0) {
			g_state.framesUntilCheck = kCheckIntervalFrames;
			std::string now = SourceSignature();
			if (now != g_state.seen) {
				g_state.seen = std::move(now);
				g_state.settleFrames = kSettleFrames;
			}
		}
		// ビルド中に変わったときは、終わってから始める
		if (g_state.settleFrames > 0) { --g_state.settleFrames; }
		if (g_state.settleFrames == 0 && !g_state.process) {
			g_state.settleFrames = -1;
			RequestBuild();
		}

		// --- 裏のビルドの終わりを覗く（待たない） ---
		if (!g_state.process || WaitForSingleObject(g_state.process, 0) != WAIT_OBJECT_0) { return false; }
		return FinishBuild();
#endif
	}

	// ===== 裏でビルドを始める =====
	void RequestBuild() {
		if (g_state.project.empty() || g_state.process) { return; }
		if (StartBuild()) {
			Log("[Script] C++ scripts changed, building...\n");
		} else {
			ReportProblem("[Script] " + g_state.lastError + "\n");
		}
	}

	Status GetStatus() { return g_state.status; }
	const std::string& LastError() { return g_state.lastError; }

	//=============================================================================
	// 読む・捨てる
	//=============================================================================


	// ===== DLL の写しを読む =====
	bool Load(const NativeApi& native, ManagedApi& api) {
		Unload();
		// 元の DLL を読むと、読んでいる間はファイルを上書きできず、次のビルドが失敗する。写しを読む。
		// 名前にプロセスの番号を入れるのは、同じゲームを2つ開いたときにぶつからないように
		const fs::path folder = g_state.outputDir / L"loaded";
		std::error_code ec;
		fs::create_directories(folder, ec);
		for (const auto& entry : fs::directory_iterator(folder, ec)) {
			std::error_code removeError; // 使っている写しは消えずに残る
			fs::remove(entry.path(), removeError);
		}
		const fs::path copy = folder / (g_state.name + L"_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(++g_loadCount) + L".dll");
		if (!fs::copy_file(g_state.dll, copy, fs::copy_options::overwrite_existing, ec)) {
			ReportProblem("[Script] cannot copy " + ToUtf8(g_state.dll) + "\n");
			return false;
		}
		g_module = LoadLibraryW(copy.c_str());
		if (!g_module) {
			ReportProblem("[Script] cannot load " + ToUtf8(copy) + " (error " + std::to_string(GetLastError()) + ")\n");
			return false;
		}
		using InitializeFn = int32_t(*)(const NativeApi*, int32_t, ManagedApi*, int32_t);
		const auto initialize = reinterpret_cast<InitializeFn>(GetProcAddress(g_module, "EwanScriptInitialize"));
		if (!initialize || initialize(&native, static_cast<int32_t>(sizeof(NativeApi)), &api, static_cast<int32_t>(sizeof(ManagedApi))) != 0) {
			ReportProblem("[Script] " + ToUtf8(g_state.dll) + " was built for another version of the engine\n");
			api = ManagedApi{};
			Unload();
			return false;
		}
		return true;
	}

	// ===== DLL を捨てる =====
	void Unload() {
		if (!g_module) { return; }
		FreeLibrary(g_module);
		g_module = nullptr;
	}
}
