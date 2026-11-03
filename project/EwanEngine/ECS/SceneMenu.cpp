#include "SceneMenu.h"
#include "SceneFlow.h"
#include "Effects/EffectEditor.h"
#include "Base/Logger.h"
#include <algorithm>
#include <cstring>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

	namespace {
		constexpr const char* kUnsavedPopup = "Unsaved Changes###SceneUnsaved";
		constexpr const char* kNewPopup = "New Scene###SceneNew";
		constexpr const char* kSaveAsPopup = "Save Scene As###SceneSaveAs";
		constexpr const char* kOpenPopup = "Open Scene###SceneOpen";

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		/// <summary>"a/b/c" の最後の "c"</summary>
		std::string LastSegment(const std::string& group) {
			const size_t slash = group.rfind('/');
			return slash == std::string::npos ? group : group.substr(slash + 1);
		}
	}

	void SceneMenu::RunAfterSaveCheck(const Context& context, const std::string& what, std::function<void()> action) {
		if (!context.inPlay && context.dirty) {
			pending_ = std::move(action);
			pendingWhat_ = what;
			openRequest_ = kUnsavedPopup;
			return;
		}
		action();
	}

	void SceneMenu::RequestOpen(const Context& context, const std::string& nameOrPath) {
		RunAfterSaveCheck(context, "opening " + SceneCatalog::NameOf(nameOrPath.ends_with(".json") ? nameOrPath : nameOrPath + ".json"),
			[open = context.open, nameOrPath] {
				std::string error;
				if (open && !open(nameOrPath, error)) { Log("[Scene] cannot open " + nameOrPath + ": " + error + "\n"); }
			});
	}

	void SceneMenu::DrawMainMenu(const Context& context) {
#ifdef USE_IMGUI
		auto prepareNew = [this] { nameInput_[0] = '\0'; nameError_.clear(); openRequest_ = kNewPopup; };

		if (ImGui::BeginMenu("File")) {
			if (ImGui::MenuItem("New Scene...", "Ctrl+N", false, !context.inPlay)) { prepareNew(); }
			if (ImGui::MenuItem("Open Scene...", "Ctrl+O")) { search_[0] = '\0'; openSelected_.clear(); openRequest_ = kOpenPopup; }
			ImGui::Separator();
			if (ImGui::MenuItem("Save", "Ctrl+S", false, !context.inPlay) && context.save) { context.save(); }
			if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S", false, !context.inPlay)) {
				strncpy_s(nameInput_, SceneCatalog::NameOf(context.currentPath).c_str(), _TRUNCATE);
				nameError_.clear();
				openRequest_ = kSaveAsPopup;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Reload (discard changes)") && context.reload) { context.reload(); }
			if (context.inPlay) { ImGui::TextDisabled("Stop Play to create or save scenes."); }
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Scene")) {
			DrawSceneMenu(context);
			ImGui::EndMenu();
		}
#else
		(void)context;
#endif
	}

	void SceneMenu::DrawSceneMenu(const Context& context) {
#ifdef USE_IMGUI
		if (ImGui::IsWindowAppearing()) {
			// 開いた瞬間に読み直す（起動中に作ったシーンもすぐ出る）
			entries_ = SceneCatalog::List();
			startup_ = context.flow ? context.flow->StartupScene() : std::string();
			search_[0] = '\0';
		}

		if (ImGui::MenuItem("New Scene...", "Ctrl+N", false, !context.inPlay)) {
			nameInput_[0] = '\0';
			nameError_.clear();
			openRequest_ = kNewPopup;
		}
		ImGui::Separator();
		ImGui::SetNextItemWidth(240.0f);
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::InputTextWithHint("##SceneSearch", "search", search_, sizeof(search_));

		if (search_[0] != '\0') {
			DrawSceneList(context, false);
			return;
		}

		if (context.flow && !context.flow->RecentScenes().empty()) {
			ImGui::SeparatorText("Recent");
			ImGui::PushID("recent");
			for (const std::string& name : context.flow->RecentScenes()) {
				auto it = std::find_if(entries_.begin(), entries_.end(), [&](const SceneCatalog::Entry& e) { return e.name == name; });
				if (it != entries_.end()) { DrawSceneItem(context, *it, it->group.empty() ? nullptr : it->group.c_str()); }
			}
			ImGui::PopID();
		}
		ImGui::SeparatorText("All scenes");
		if (entries_.empty()) { ImGui::TextDisabled("No scenes in %s", SceneCatalog::kFolder); }
		DrawFolder(context, "");
		if (context.inPlay) { ImGui::TextDisabled("Playing: the game keeps running in the next scene."); }
#else
		(void)context;
#endif
	}

	void SceneMenu::DrawFolder(const Context& context, const std::string& group) {
#ifdef USE_IMGUI
		// すぐ下のフォルダ（入れ子は開いた先で）
		const std::string prefix = group.empty() ? std::string() : group + "/";
		std::vector<std::string> children;
		for (const SceneCatalog::Entry& e : entries_) {
			if (e.group == group || !e.group.starts_with(prefix)) { continue; }
			const size_t slash = e.group.find('/', prefix.size());
			const std::string child = slash == std::string::npos ? e.group : e.group.substr(0, slash);
			if (std::find(children.begin(), children.end(), child) == children.end()) { children.push_back(child); }
		}
		for (const std::string& child : children) {
			if (ImGui::BeginMenu(LastSegment(child).c_str())) {
				DrawFolder(context, child);
				ImGui::EndMenu();
			}
		}
		for (const SceneCatalog::Entry& e : entries_) {
			if (e.group == group) { DrawSceneItem(context, e, nullptr); }
		}
#else
		(void)context;
		(void)group;
#endif
	}

	void SceneMenu::DrawSceneItem(const Context& context, const SceneCatalog::Entry& entry, const char* hint) {
#ifdef USE_IMGUI
		const bool isStartup = entry.name == startup_;
		std::string label = entry.name;
		if (isStartup) { label += "  [start]"; }
		if (entry.duplicate) { label += "  (name used twice)"; }

		ImGui::PushID(entry.path.c_str());
		if (ImGui::MenuItem(label.c_str(), hint, entry.path == context.currentPath, !entry.duplicate)) {
			RequestOpen(context, entry.path);
		}
		ImGui::SetItemTooltip("%s\nRight-click: startup scene", entry.path.c_str());
		if (context.flow && ImGui::BeginPopupContextItem("startup")) {
			std::string error;
			if (isStartup) {
				if (ImGui::MenuItem("Clear startup scene") && !context.flow->SetStartupScene("", &error)) { Log("[Scene] " + error + "\n"); }
			} else if (ImGui::MenuItem("Set as startup scene") && !context.flow->SetStartupScene(entry.name, &error)) {
				Log("[Scene] " + error + "\n");
			}
			startup_ = context.flow->StartupScene();
			ImGui::EndPopup();
		}
		ImGui::PopID();
#else
		(void)context;
		(void)entry;
		(void)hint;
#endif
	}

	void SceneMenu::DrawSceneList(const Context& context, bool forOpenWindow) {
#ifdef USE_IMGUI
		const std::string filter = Lower(search_);
		bool any = false;
		for (const SceneCatalog::Entry& e : entries_) {
			if (!filter.empty() && Lower(e.name).find(filter) == std::string::npos) { continue; }
			any = true;
			if (!forOpenWindow) {
				DrawSceneItem(context, e, e.group.empty() ? nullptr : e.group.c_str());
				continue;
			}
			ImGui::PushID(e.path.c_str());
			ImGui::BeginDisabled(e.duplicate);
			std::string label = e.name + (e.name == startup_ ? "  [start]" : "") + (e.path == context.currentPath ? "  (open)" : "");
			if (ImGui::Selectable(label.c_str(), openSelected_ == e.path, ImGuiSelectableFlags_AllowDoubleClick)) {
				openSelected_ = e.path;
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
					ImGui::CloseCurrentPopup();
					RequestOpen(context, e.path);
				}
			}
			ImGui::EndDisabled();
			if (!e.group.empty()) {
				ImGui::SameLine();
				ImGui::TextDisabled("%s", e.group.c_str());
			}
			ImGui::PopID();
		}
		if (!any) { ImGui::TextDisabled("No match"); }
#else
		(void)context;
		(void)forOpenWindow;
#endif
	}

	void SceneMenu::DrawPopups(const Context& context) {
#ifdef USE_IMGUI
		// ショートカット（文字を打っている間・別の窓が開いている間は効かせない）
		// エフェクトエディタの窓に触っている間は、Ctrl+S などはエフェクトの方に効く
		if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && !EffectEditor::HasFocus()) {
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N) && !context.inPlay) {
				nameInput_[0] = '\0';
				nameError_.clear();
				openRequest_ = kNewPopup;
			}
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
				search_[0] = '\0';
				openSelected_.clear();
				openRequest_ = kOpenPopup;
			}
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && context.save) {
				if (context.inPlay) { Log("[Scene] not saved: stop Play first\n"); } else { context.save(); }
			}
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S) && !context.inPlay) {
				strncpy_s(nameInput_, SceneCatalog::NameOf(context.currentPath).c_str(), _TRUNCATE);
				nameError_.clear();
				openRequest_ = kSaveAsPopup;
			}
		}

		if (!openRequest_.empty()) {
			if (openRequest_ == kOpenPopup) {
				entries_ = SceneCatalog::List();
				startup_ = context.flow ? context.flow->StartupScene() : std::string();
			}
			ImGui::OpenPopup(openRequest_.c_str());
			openRequest_.clear();
		}

		// ---- 保存の確認 ----
		if (ImGui::BeginPopupModal(kUnsavedPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			ImGui::Text("%s has unsaved changes.", SceneCatalog::NameOf(context.currentPath).c_str());
			ImGui::Text("Save them before %s?", pendingWhat_.c_str());
			ImGui::Spacing();
			if (ImGui::Button("Save", { 120.0f, 0.0f })) {
				// 保存できなかったら進まない（変更を失わないように）
				if (context.save && context.save() && pending_) { pending_(); }
				pending_ = nullptr;
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Don't Save", { 120.0f, 0.0f })) {
				if (pending_) { pending_(); }
				pending_ = nullptr;
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel", { 120.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
				pending_ = nullptr;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		// ---- 名前を打つ窓（新しいシーン・別名で保存） ----
		auto nameWindow = [&](const char* popup, const char* action, const std::function<void(const std::string&)>& onAccept) {
			if (!ImGui::BeginPopupModal(popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
			ImGui::TextDisabled("Name (A-Z a-z 0-9 _ -). Use / for a folder: stages/stage1");
			ImGui::TextDisabled("Saved as %s/<name>.json", SceneCatalog::kFolder);
			if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
			ImGui::SetNextItemWidth(360.0f);
			const bool entered = ImGui::InputText("##SceneName", nameInput_, sizeof(nameInput_), ImGuiInputTextFlags_EnterReturnsTrue);
			if (!nameError_.empty()) { ImGui::TextColored({ 1.0f, 0.45f, 0.4f, 1.0f }, "%s", nameError_.c_str()); }
			if (ImGui::Button(action, { 120.0f, 0.0f }) || entered) {
				nameError_ = SceneCatalog::ValidateNewName(nameInput_);
				if (nameError_.empty()) {
					ImGui::CloseCurrentPopup();
					onAccept(nameInput_);
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel", { 120.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
			ImGui::EndPopup();
		};
		nameWindow(kNewPopup, "Create", [&](const std::string& name) {
			RunAfterSaveCheck(context, "creating " + name, [create = context.createAndOpen, name] {
				std::string error;
				if (create && !create(name, error)) { Log("[Scene] cannot create " + name + ": " + error + "\n"); }
			});
		});
		nameWindow(kSaveAsPopup, "Save", [&](const std::string& name) {
			std::string error;
			if (context.saveAs && !context.saveAs(name, error)) { Log("[Scene] cannot save as " + name + ": " + error + "\n"); }
		});

		// ---- 開く窓 ----
		if (ImGui::BeginPopupModal(kOpenPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
			ImGui::SetNextItemWidth(360.0f);
			ImGui::InputTextWithHint("##OpenSearch", "search", search_, sizeof(search_));
			ImGui::BeginChild("##OpenList", { 360.0f, 260.0f }, ImGuiChildFlags_Borders);
			DrawSceneList(context, true);
			ImGui::EndChild();
			ImGui::BeginDisabled(openSelected_.empty());
			if (ImGui::Button("Open", { 120.0f, 0.0f })) {
				ImGui::CloseCurrentPopup();
				RequestOpen(context, openSelected_);
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("Cancel", { 120.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
			if (context.inPlay) { ImGui::TextDisabled("Playing: the game keeps running in the next scene."); }
			ImGui::EndPopup();
		}

		// 確認の窓は、開く窓を閉じた同じフレームで頼まれることがある。そのときは次のフレームで開く（上の openRequest_）
#else
		(void)context;
#endif
	}
}
