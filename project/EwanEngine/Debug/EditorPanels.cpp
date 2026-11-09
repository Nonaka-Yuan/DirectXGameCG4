#include "EditorPanels.h"
#include "CommandPalette.h"
#include <algorithm>
#include <cstring>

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

		Panel& FindOrAdd(const std::string& name) {
			auto it = std::find_if(g_panels.begin(), g_panels.end(), [&](const Panel& p) { return p.name == name; });
			if (it != g_panels.end()) { return *it; }
			g_panels.push_back({ name });
			return g_panels.back();
		}

		// ---- imgui.ini: [EwanPanels][Open] の下に「名前=0/1」 ----
		void* ReadOpen(ImGuiContext*, ImGuiSettingsHandler*, const char* name) {
			return std::strcmp(name, "Open") == 0 ? reinterpret_cast<void*>(1) : nullptr;
		}
		void ReadLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
			const char* equal = std::strrchr(line, '=');
			if (!equal || equal == line) { return; }
			Panel& panel = FindOrAdd(std::string(line, equal));
			panel.open = equal[1] != '0';
			panel.onlyFromIni = true;
		}
		void WriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
			out->appendf("[%s][Open]\n", handler->TypeName);
			for (const Panel& panel : g_panels) {
				if (panel.closable) { out->appendf("%s=%d\n", panel.name.c_str(), panel.open ? 1 : 0); }
			}
			out->append("\n");
		}
	}
#endif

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

	bool IsOpen(const std::string& name) {
#ifdef USE_IMGUI
		auto it = std::find_if(g_panels.begin(), g_panels.end(), [&](const Panel& p) { return p.name == name; });
		return it == g_panels.end() || it->open;
#else
		(void)name;
		return false;
#endif
	}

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
		ImGui::EndMenu();
#endif
	}
}
