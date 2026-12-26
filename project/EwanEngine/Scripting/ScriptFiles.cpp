#include "ScriptFiles.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <regex>
#include <set>
#include <sstream>

#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <shellapi.h>

#include "ScriptHost.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#include "ECS/Registry.h"

using nlohmann::json;
namespace fs = std::filesystem;

namespace EwanEngine::ScriptFiles {

	namespace {
		//=============================================================================
		// 内部の状態と道具
		//=============================================================================


		uint32_t g_generation = 0;
		bool g_commandsRegistered = false;

		// ===== scripts のフォルダ =====
		fs::path Folder() { return GetGameRoot() / L"scripts"; }

		// ===== UTF-8 の文字列をパスに =====
		fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

		// ===== パスを UTF-8 の文字列に =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		// ===== ファイルの中身を全部読む =====
		std::string ReadText(const fs::path& path) {
			std::ifstream file(path, std::ios::binary);
			std::stringstream text;
			text << file.rdbuf();
			return text.str();
		}

		// ===== .cs を全部並べる =====
		/// <summary>scripts の中の .cs を全部（ビルドの出力の obj と bin は見ない）</summary>
		std::vector<fs::path> SourceFiles() {
			std::vector<fs::path> files;
			std::error_code ec;
			fs::recursive_directory_iterator it(Folder(), fs::directory_options::skip_permission_denied, ec);
			const fs::recursive_directory_iterator end;
			for (; !ec && it != end; it.increment(ec)) {
				if (it->is_directory(ec)) {
					const std::wstring name = it->path().filename().wstring();
					if (name == L"obj" || name == L"bin") { it.disable_recursion_pending(); }
					continue;
				}
				const std::wstring ext = it->path().extension().wstring();
				if (ext == L".cs" || ext == L".cpp" || ext == L".h") { files.push_back(it->path()); }
			}
			return files;
		}

		// ===== C# の名前空間 =====
		/// <summary>csproj の RootNamespace。書いてなければゲームのフォルダの名前</summary>
		std::string RootNamespace() {
			std::error_code ec;
			for (const auto& file : fs::directory_iterator(Folder(), ec)) {
				if (file.path().extension() != L".csproj") { continue; }
				const std::string text = ReadText(file.path());
				std::smatch match;
				if (std::regex_search(text, match, std::regex("<RootNamespace>\\s*([^<\\s]+)\\s*</RootNamespace>"))) { return match[1].str(); }
			}
			return ToUtf8(GetGameRoot().filename());
		}
	}

	//=============================================================================
	// 一覧・探す・開く
	//=============================================================================


	// ===== スクリプトの名前の一覧 =====
	std::vector<std::string> List() {
		std::set<std::string> names; // 名前の順に並べ、同じ名前を1つにする
		for (const fs::path& file : SourceFiles()) { names.insert(ToUtf8(file.stem())); }
		return { names.begin(), names.end() };
	}

	// ===== 部品の名前からファイルを探す =====
	fs::path Find(const std::string& name) {
		const std::vector<fs::path> files = SourceFiles();
		const fs::path wanted = FromUtf8(name);
		for (const fs::path& file : files) {
			if (file.stem() == wanted) { return file; }
		}
		// 部品の名前とファイルの名前が違うこともある（1つのファイルに2つのクラスなど）
		const std::regex declared("\\bclass\\s+" + name + "\\b");
		for (const fs::path& file : files) {
			if (std::regex_search(ReadText(file), declared)) { return file; }
		}
		return {};
	}

	// ===== .cs に関連付けたアプリで開く =====
	bool Open(const std::string& name, std::string* error) {
		const fs::path file = Find(name);
		if (file.empty()) {
			if (error) { *error = "no script for " + name + " under " + ToUtf8(Folder()); }
			return false;
		}
		// 32 以下は失敗（.cs に関連付けられたアプリが無いなど）
		const HINSTANCE result = ShellExecuteW(nullptr, L"open", file.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		if (reinterpret_cast<INT_PTR>(result) > 32) { return true; }
		Log("[Script] cannot open " + ToUtf8(file) + " (no app for .cs?); opening the folder instead\n");
		ShellExecuteW(nullptr, L"open", Folder().wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		if (error) { *error = "cannot open " + ToUtf8(file) + " (is an app set for .cs files?)"; }
		return false;
	}

	//=============================================================================
	// 新しく作る
	//=============================================================================


	// ===== 新しい名前を確かめる =====
	std::string ValidateNewName(const std::string& name) {
		if (name.empty()) { return "enter a name"; }
		if (!std::isalpha(static_cast<unsigned char>(name.front()))) { return "start with a letter (A-Z a-z)"; }
		for (unsigned char c : name) {
			if (!(std::isalnum(c) || c == '_')) { return "use only A-Z a-z 0-9 _ (it is also the C# class name)"; }
		}
		if (ComponentRegistry::FindByName(name)) { return name + " is already a component"; }
		if (!Find(name).empty()) { return name + " already exists in scripts/"; }
		return {};
	}

	// ===== ひな形の .cs を作る =====
	bool Create(const std::string& name, std::string* error) {
		if (const std::string problem = ValidateNewName(name); !problem.empty()) {
			if (error) { *error = problem; }
			return false;
		}

		// --- ひな形の中身 ---
		const std::string text =
			"using System.Numerics;\n"
			"using EwanEngine;\n"
			"\n"
			"namespace " + RootNamespace() + ";\n"
			"\n"
			"/// <summary>" + name + "（public なフィールドはインスペクタに出て、シーンに保存される）</summary>\n"
			"public sealed class " + name + " : Behaviour\n"
			"{\n"
			"    public override void Start()\n"
			"    {\n"
			"    }\n"
			"\n"
			"    public override void Update()\n"
			"    {\n"
			"    }\n"
			"}\n";

		// --- 書き出す ---
		std::error_code ec;
		fs::create_directories(Folder(), ec);
		const fs::path path = Folder() / FromUtf8(name + ".cs");
		std::ofstream file(path, std::ios::binary);
		if (!file) {
			if (error) { *error = "cannot write " + ToUtf8(path); }
			return false;
		}
		file << text;
		++g_generation;
		Log("[Script] created " + ToUtf8(path) + "\n");
		return true;
	}

	// ===== 作った回数（一覧の読み直しの目印） =====
	uint32_t Generation() { return g_generation; }

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== script.* の命令を載せる =====
	void RegisterRemoteCommands() {
		if (g_commandsRegistered) { return; }
		g_commandsRegistered = true;
		using Result = std::optional<json>;
		RemoteConsole::Register("script.list", "C# files of this game, and the C# components now loaded", [](const json&, uint64_t) -> Result {
			return json{ { "files", List() }, { "components", ScriptHost::GetComponentNames() } };
		});
		RemoteConsole::Register("script.find", "the file of a script or a C# component. args: {name}", [](const json& args, uint64_t) -> Result {
			const std::string name = args.at("name").get<std::string>();
			const fs::path file = Find(name);
			if (file.empty()) { throw std::runtime_error("no script for " + name); }
			return json{ { "path", ToUtf8(file) } };
		});
		RemoteConsole::Register("script.open", "open a script in the app set for .cs files. args: {name}", [](const json& args, uint64_t) -> Result {
			std::string error;
			if (!Open(args.at("name").get<std::string>(), &error)) { throw std::runtime_error(error); }
			return json::object();
		});
		RemoteConsole::Register("script.new", "create scripts/<name>.cs from the template (Debug builds it and it becomes a component). args: {name}", [](const json& args, uint64_t) -> Result {
			const std::string name = args.at("name").get<std::string>();
			std::string error;
			if (!Create(name, &error)) { throw std::runtime_error(error); }
			return json{ { "path", ToUtf8(Find(name)) } };
		});
	}
}
