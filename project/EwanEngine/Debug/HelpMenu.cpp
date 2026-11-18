#include "HelpMenu.h"
#ifdef USE_IMGUI
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "externals/imgui/imgui.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <shellapi.h>

#include "Base/AssetPath.h"
#include "Base/Logger.h"
#endif

namespace EwanEngine::HelpMenu {

#ifdef USE_IMGUI
	namespace {
		struct Chapter {
			std::string title;
			std::filesystem::path file;
		};

		//=============================================================================
		// 内部の道具（章を読む・開く）
		//=============================================================================


		// ===== 手引きの HTML のフォルダ =====
		/// <summary>手引きの HTML の置き場所（エンジンのフォルダ project/EwanEngine から見て ../../docs/guide/html）</summary>
		std::filesystem::path GuideFolder() {
			return (GetEngineRoot() / L".." / L".." / L"docs" / L"guide" / L"html").lexically_normal();
		}

		// ===== 章の並びを読む =====
		/// <summary>toc.json を読む。無い・壊れていれば空</summary>
		std::vector<Chapter> ReadChapters() {
			std::vector<Chapter> chapters;
			std::ifstream file(GuideFolder() / L"toc.json", std::ios::binary);
			if (!file) { return chapters; }
			const nlohmann::json toc = nlohmann::json::parse(file, nullptr, false);
			if (toc.is_discarded() || !toc.contains("chapters") || !toc["chapters"].is_array()) { return chapters; }
			for (const nlohmann::json& c : toc["chapters"]) {
				if (!c.is_object() || !c.contains("title") || !c.contains("file")) { continue; }
				const std::string name = c["file"].get<std::string>();
				chapters.push_back({ c["title"].get<std::string>(), GuideFolder() / std::filesystem::path(std::u8string(name.begin(), name.end())) });
			}
			return chapters;
		}

		// ===== ブラウザで開く =====
		void Open(const std::filesystem::path& page) {
			// 既定のブラウザで開く（ShellExecute。失敗はログに出すだけ）
			const HINSTANCE result = ShellExecuteW(nullptr, L"open", page.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			if (reinterpret_cast<INT_PTR>(result) <= 32) {
				const std::u8string u8 = page.u8string();
				Log("[Help] cannot open " + std::string(u8.begin(), u8.end()) + "\n");
			}
		}

		std::vector<Chapter> g_chapters;
	}

	//=============================================================================
	// Help メニュー
	//=============================================================================


	// ===== メニューバーの Help =====
	void Draw() {
		if (!ImGui::BeginMenu("Help")) { return; }
		// 開いた瞬間に読み直す（手引きを作り直したら、そのまま新しい章が出る）
		if (ImGui::IsWindowAppearing()) { g_chapters = ReadChapters(); }
		if (g_chapters.empty()) {
			ImGui::TextDisabled("手引きの HTML がありません");
			ImGui::TextDisabled("node project/tools/guide/build.mjs で作れます");
		}
		for (size_t i = 0; i < g_chapters.size(); ++i) {
			// 付録の前に区切り
			if (i > 0 && g_chapters[i].title.starts_with("付録") && !g_chapters[i - 1].title.starts_with("付録")) { ImGui::Separator(); }
			if (ImGui::MenuItem(g_chapters[i].title.c_str())) { Open(g_chapters[i].file); }
		}
		ImGui::Separator();
		if (ImGui::MenuItem("手引きのフォルダを開く")) { Open(GuideFolder()); }
		ImGui::SetItemTooltip("docs/guide/html（正は docs/guide/*.md）");
		ImGui::EndMenu();
	}

	// ===== 章の名前の一覧 =====
	std::vector<std::string> ChapterTitles() {
		std::vector<std::string> titles;
		for (const Chapter& chapter : ReadChapters()) { titles.push_back(chapter.title); }
		return titles;
	}

	// ===== 名前の章を開く =====
	bool OpenChapter(const std::string& title) {
		for (const Chapter& chapter : ReadChapters()) {
			if (chapter.title == title) { Open(chapter.file); return true; }
		}
		return false;
	}
#else
	//=============================================================================
	// ImGui の無い構成（何もしない）
	//=============================================================================


	// ===== メニューバーの Help（無し） =====
	void Draw() {}

	// ===== 章の名前の一覧（空） =====
	std::vector<std::string> ChapterTitles() { return {}; }

	// ===== 名前の章を開く（開けない） =====
	bool OpenChapter(const std::string&) { return false; }
#endif
}
