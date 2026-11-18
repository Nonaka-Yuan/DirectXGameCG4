#include "EditorPanels.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "CommandPalette.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_internal.h"
#endif

namespace EwanEngine::EditorPanels {

#ifdef USE_IMGUI
	namespace {
		struct Panel {
			std::string name;
			bool open = true;
			bool closable = true;
			/// <summary>表に載ったのが imgui.ini を読んだからか（まだ描いていない）。描いたら false</summary>
			bool onlyFromIni = false;
			bool focusRequested = false;
		};
		std::vector<Panel> g_panels;

		//=============================================================================
		// 内部の道具（パネルの表）
		//=============================================================================


		// ===== 名前でパネルを探す（無ければ足す） =====
		Panel& FindOrAdd(const std::string& name) {
			auto it = std::find_if(g_panels.begin(), g_panels.end(), [&](const Panel& p) { return p.name == name; });
			if (it != g_panels.end()) { return *it; }
			g_panels.push_back({ name });
			return g_panels.back();
		}

		//=============================================================================
		// imgui.ini の読み書き（[EwanPanels][Open] の下に「名前=0/1」）
		//=============================================================================


		// ===== 節の始まりを読む =====
		void* ReadOpen(ImGuiContext*, ImGuiSettingsHandler*, const char* name) {
			return std::strcmp(name, "Open") == 0 ? reinterpret_cast<void*>(1) : nullptr;
		}

		// ===== 1行（名前=0/1）を読む =====
		void ReadLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
			const char* equal = std::strrchr(line, '=');
			if (!equal || equal == line) { return; }
			Panel& panel = FindOrAdd(std::string(line, equal));
			panel.open = equal[1] != '0';
			panel.onlyFromIni = true;
		}

		// ===== 開いているかを全部書く =====
		void WriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
			out->appendf("[%s][Open]\n", handler->TypeName);
			for (const Panel& panel : g_panels) {
				if (panel.closable) { out->appendf("%s=%d\n", panel.name.c_str(), panel.open ? 1 : 0); }
			}
			out->append("\n");
		}
	}
#endif

	//=============================================================================
	// パネルを開く・閉じる
	//=============================================================================


	// ===== パネルを始める（ImGui::Begin の代わり） =====
	bool Begin(const char* name, int imguiWindowFlags, bool closable, bool* contentVisible) {
#ifdef USE_IMGUI
		Panel& panel = FindOrAdd(name);
		panel.closable = closable;
		panel.onlyFromIni = false;
		if (!closable) { panel.open = true; }
		if (!panel.open) {
			if (contentVisible) { *contentVisible = false; }
			return false;
		}
		if (panel.focusRequested) {
			// タブの裏にあっても前に出す
			ImGui::SetNextWindowFocus();
			panel.focusRequested = false;
		}
		bool open = true;
		const bool visible = ImGui::Begin(name, closable ? &open : nullptr, imguiWindowFlags);
		if (!open) {
			// ✕ で閉じた。次のフレームから描かない（このフレームは End まで描く）
			panel.open = false;
			ImGui::MarkIniSettingsDirty();
		}
		if (contentVisible) { *contentVisible = visible; }
		return true;
#else
		(void)name; (void)imguiWindowFlags; (void)closable;
		if (contentVisible) { *contentVisible = false; }
		return false;
#endif
	}

	// ===== 開いて前に出す =====
	void Open(const std::string& name) {
#ifdef USE_IMGUI
		Panel& panel = FindOrAdd(name);
		if (!panel.open) { ImGui::MarkIniSettingsDirty(); }
		panel.open = true;
		panel.focusRequested = true;
#else
		(void)name;
#endif
	}

	// ===== 閉じる =====
	void Close(const std::string& name) {
#ifdef USE_IMGUI
		Panel& panel = FindOrAdd(name);
		if (!panel.closable) { return; }
		if (panel.open) { ImGui::MarkIniSettingsDirty(); }
		panel.open = false;
#else
		(void)name;
#endif
	}

	// ===== 開いているか =====
	bool IsOpen(const std::string& name) {
#ifdef USE_IMGUI
		auto it = std::find_if(g_panels.begin(), g_panels.end(), [&](const Panel& p) { return p.name == name; });
		return it == g_panels.end() || it->open;
#else
		(void)name;
		return false;
#endif
	}

	// ===== 表に載っているパネルの一覧 =====
	std::vector<Info> List() {
		std::vector<Info> list;
#ifdef USE_IMGUI
		for (const Panel& panel : g_panels) {
			// imgui.ini にだけあって、このゲームでは描かない物（前に開いたゲームのパネル）は出さない
			if (!panel.onlyFromIni) { list.push_back({ panel.name, panel.open, panel.closable }); }
		}
#endif
		return list;
	}

	// ===== imgui.ini の読み書き手を足す =====
	void InstallSettingsHandler() {
#ifdef USE_IMGUI
		ImGuiSettingsHandler handler;
		handler.TypeName = "EwanPanels";
		handler.TypeHash = ImHashStr("EwanPanels");
		handler.ReadOpenFn = ReadOpen;
		handler.ReadLineFn = ReadLine;
		handler.WriteAllFn = WriteAll;
		ImGui::AddSettingsHandler(&handler);
#endif
	}

	// ===== メニューバーの Window =====
	void DrawWindowMenu() {
#ifdef USE_IMGUI
		if (!ImGui::BeginMenu("Window")) { return; }
		if (ImGui::MenuItem("コマンドパレット", "P")) { CommandPalette::Open(); }
		ImGui::Separator();
		for (const Info& info : List()) {
			if (!info.closable) { continue; }
			if (ImGui::MenuItem(info.name.c_str(), nullptr, info.open)) {
				if (info.open) { Close(info.name); } else { Open(info.name); }
			}
		}
		ImGui::Separator();
		if (ImGui::MenuItem("テンプレの配置に戻す", nullptr, false, HasLayoutTemplate())) { RequestRestoreLayoutTemplate(); }
		ImGui::SetItemTooltip("パネルの位置・大きさ・重ね方と、開いているかを、テンプレに戻します（文字の大きさは変えません）");
		if (ImGui::MenuItem("今の配置をテンプレにする")) { RequestSaveLayoutTemplate(); }
		ImGui::SetItemTooltip("project/EwanEngine/resources/templates/editor_layout.ini に書きます（どのゲームでも同じ。git に入れる）。\nimgui.ini の無いゲームを初めて開いたときも、この配置で始まります");
		ImGui::EndMenu();
#endif
	}

	//=============================================================================
	// 配置のテンプレ
	//=============================================================================


	namespace {
		bool g_saveRequested = false;
		bool g_restoreRequested = false;

#ifdef USE_IMGUI
		// ===== imgui.ini から配置の分だけを取る =====
		/// <summary>imgui.ini の文から、配置の分（[Window]・[Docking]・[EwanPanels]）だけを残す</summary>
		/// <remarks>
		/// テンプレは git でチームが共有するので、**配置を変えたときだけ差分が出る**ようにする。
		/// - 窓はパネルの表に載っている物と、ドックスペースの土台・エフェクトエディタだけ（その人がたまたま開いた窓・もう無いパネルは入れない）
		/// - 「最後に使った日」（LastUsed）の行は入れない（保存した日で変わる）
		/// </remarks>
		std::string LayoutSectionsOnly(const std::string& ini) {
			// --- 残す窓の判定 ---
			auto isPanel = [](const std::string& name) {
				return std::any_of(g_panels.begin(), g_panels.end(), [&](const Panel& p) { return p.name == name && !p.onlyFromIni; });
			};
			auto isLayoutWindow = [&](const std::string& name) {
				return name.starts_with("WindowOverViewport_") || name == "EffectEditor" || isPanel(name);
			};

			// --- 1行ずつ見て、配置の節だけ残す ---
			std::string out;
			bool keep = false;
			bool inPanels = false;
			size_t start = 0;
			while (start < ini.size()) {
				size_t end = ini.find('\n', start);
				if (end == std::string::npos) { end = ini.size(); }
				std::string line = ini.substr(start, end - start);
				if (!line.empty() && line.back() == '\r') { line.pop_back(); }
				start = end + 1;
				if (!line.empty() && line[0] == '[') {
					constexpr std::string_view kWindow = "[Window][";
					if (line.starts_with(kWindow) && line.back() == ']') {
						keep = isLayoutWindow(line.substr(kWindow.size(), line.size() - kWindow.size() - 1));
					} else {
						keep = line.starts_with("[Docking]") || line.starts_with("[EwanPanels]");
					}
					inPanels = line.starts_with("[EwanPanels]");
				} else if (inPanels && line.find('=') != std::string::npos && !isPanel(line.substr(0, line.find('=')))) {
					continue; // このゲームで描いていないパネル（前に開いた別のゲームの物）
				}
				if (!keep || line.starts_with("LastUsed=")) { continue; }
				out += line + "\n";
			}
			return out;
		}

		// ===== ファイルを丸ごと読む =====
		bool ReadFile(const std::filesystem::path& path, std::string& out) {
			std::ifstream file(path, std::ios::binary);
			if (!file) { return false; }
			out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
			return true;
		}

#endif

		// ===== テンプレのファイルの場所 =====
		std::filesystem::path TemplateFile() {
			return GetEngineRoot() / L"resources" / L"templates" / L"editor_layout.ini";
		}
	}

	// ===== テンプレの場所（UTF-8） =====
	std::string LayoutTemplatePath() {
		const std::u8string u8 = TemplateFile().generic_u8string();
		return std::string(u8.begin(), u8.end());
	}

	// ===== テンプレのファイルがあるか =====
	bool HasLayoutTemplate() {
		std::error_code ec;
		return std::filesystem::is_regular_file(TemplateFile(), ec);
	}

	// ===== テンプレに書くのを頼む =====
	void RequestSaveLayoutTemplate() { g_saveRequested = true; }

	// ===== テンプレに戻すのを頼む =====
	void RequestRestoreLayoutTemplate() { g_restoreRequested = true; }

	// ===== 頼まれた保存・戻すをする =====
	void ApplyLayoutRequests(std::string* error) {
#ifdef USE_IMGUI
		// --- 今の配置をテンプレに書く ---
		if (g_saveRequested) {
			g_saveRequested = false;
			const std::string text = LayoutSectionsOnly(ImGui::SaveIniSettingsToMemory());
			std::ofstream file(TemplateFile(), std::ios::binary | std::ios::trunc);
			if (file && (file << text)) {
				Log("[Editor] saved the panel layout template to " + LayoutTemplatePath() + "\n");
			} else {
				if (error) { *error = "cannot write " + LayoutTemplatePath(); }
				Log("[Editor] cannot write " + LayoutTemplatePath() + "\n");
			}
		}
		// --- テンプレの配置に戻す ---
		if (g_restoreRequested) {
			g_restoreRequested = false;
			std::string text;
			if (!ReadFile(TemplateFile(), text)) {
				if (error) { *error = "no layout template: " + LayoutTemplatePath(); }
				Log("[Editor] no layout template: " + LayoutTemplatePath() + "\n");
				return;
			}
			// フレームの間（NewFrame の前）に読む。今ある窓にも位置・ドッキングが当たる
			ImGui::LoadIniSettingsFromMemory(text.c_str(), text.size());
			ImGui::MarkIniSettingsDirty();
			Log("[Editor] restored the panel layout from the template\n");
		}
#else
		(void)error;
#endif
	}

	// ===== 起動時にテンプレを読む =====
	bool LoadLayoutTemplateNow() {
#ifdef USE_IMGUI
		std::string text;
		if (!ReadFile(TemplateFile(), text)) { return false; }
		ImGui::LoadIniSettingsFromMemory(text.c_str(), text.size());
		ImGui::MarkIniSettingsDirty();
		Log("[Editor] no imgui.ini: started from the panel layout template\n");
		return true;
#else
		return false;
#endif
	}
}
