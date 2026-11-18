#include "SceneMenu.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "SceneFlow.h"
#include "Effects/EffectEditor.h"
#include "Debug/PackageWindow.h"
#include "Base/Logger.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

	//=============================================================================
	// 内部の道具（窓の名前・文字）
	//=============================================================================


	namespace {
		// 窓の名前（### の後ろが ImGui の ID。見出しの言葉を変えても同じ窓のまま）
		constexpr const char* kUnsavedPopup = "保存していない変更###SceneUnsaved";
		constexpr const char* kNewPopup = "新しいシーン###SceneNew";
		constexpr const char* kSaveAsPopup = "シーンを別名で保存###SceneSaveAs";
		constexpr const char* kOpenPopup = "シーンを開く###SceneOpen";

		// ===== 小文字にする =====
		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		// ===== フォルダの最後の名前 =====
		/// <summary>"a/b/c" の最後の "c"</summary>
		std::string LastSegment(const std::string& group) {
			const size_t slash = group.rfind('/');
			return slash == std::string::npos ? group : group.substr(slash + 1);
		}
	}

	//=============================================================================
	// 保存の確認と開く
	//=============================================================================


	// ===== 保存していない変更があれば聞いてからする =====
	void SceneMenu::RunAfterSaveCheck(const Context& context, const std::string& what, std::function<void()> action) {
		if (!context.inPlay && context.dirty) {
			pending_ = std::move(action);
			pendingWhat_ = what;
			openRequest_ = kUnsavedPopup;
			return;
		}
		action();
	}

	// ===== シーンを開く（保存の確認つき） =====
	void SceneMenu::RequestOpen(const Context& context, const std::string& nameOrPath) {
		RunAfterSaveCheck(context, SceneCatalog::NameOf(nameOrPath.ends_with(".json") ? nameOrPath : nameOrPath + ".json") + " を開く",
			[open = context.open, nameOrPath] {
				std::string error;
				if (open && !open(nameOrPath, error)) { Log("[Scene] cannot open " + nameOrPath + ": " + error + "\n"); }
			});
	}

	//=============================================================================
	// エディタ（ImGui のメニュー）
	//=============================================================================


	// ===== メニューバーの File と Scene =====
	void SceneMenu::DrawMainMenu(const Context& context) {
#ifdef USE_IMGUI
		auto prepareNew = [this] { nameInput_[0] = '\0'; nameError_.clear(); openRequest_ = kNewPopup; };

		// --- File ---
		if (ImGui::BeginMenu("File")) {
			if (ImGui::MenuItem("新しいシーン...", "Ctrl+N", false, !context.inPlay)) { prepareNew(); }
			if (ImGui::MenuItem("シーンを開く...", "Ctrl+O")) { search_[0] = '\0'; openSelected_.clear(); openRequest_ = kOpenPopup; }
			ImGui::Separator();
			if (ImGui::MenuItem("保存", "Ctrl+S", false, !context.inPlay) && context.save) { context.save(); }
			if (ImGui::MenuItem("別名で保存...", "Ctrl+Shift+S", false, !context.inPlay)) {
				strncpy_s(nameInput_.data(), nameInput_.size(), SceneCatalog::NameOf(context.currentPath).c_str(), _TRUNCATE);
				nameError_.clear();
				openRequest_ = kSaveAsPopup;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("読み直す（変更を捨てる）") && context.reload) { context.reload(); }
			ImGui::Separator();
			if (ImGui::MenuItem("配布物を作る...")) { PackageWindow::Open(); }
			ImGui::SetItemTooltip("exe/（そのまま動く・.NET 同梱）と project/（ソース）を generated/package に作ります");
			if (context.inPlay) { ImGui::TextDisabled("シーンを作る・保存するには再生を止めてください"); }
			ImGui::EndMenu();
		}

		// --- Scene ---
		if (ImGui::BeginMenu("Scene")) {
			DrawSceneMenu(context);
			ImGui::EndMenu();
		}
#else
		(void)context;
#endif
	}

	// ===== Scene メニューの中身 =====
	void SceneMenu::DrawSceneMenu(const Context& context) {
#ifdef USE_IMGUI
		// --- 開いた瞬間に一覧を読み直す ---
		if (ImGui::IsWindowAppearing()) {
			// 開いた瞬間に読み直す（起動中に作ったシーンもすぐ出る）
			entries_ = SceneCatalog::List();
			startup_ = context.flow ? context.flow->StartupScene() : std::string();
			search_[0] = '\0';
		}

		// --- 新しいシーン・探す ---
		if (ImGui::MenuItem("新しいシーン...", "Ctrl+N", false, !context.inPlay)) {
			nameInput_[0] = '\0';
			nameError_.clear();
			openRequest_ = kNewPopup;
		}
		ImGui::Separator();
		ImGui::SetNextItemWidth(240.0f);
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::InputTextWithHint("##SceneSearch", "探す", search_.data(), search_.size());

		if (search_[0] != '\0') {
			DrawSceneList(context, false);
			return;
		}

		// --- 最近開いたシーン・全部のシーン ---
		if (context.flow && !context.flow->RecentScenes().empty()) {
			ImGui::SeparatorText("最近開いたシーン");
			ImGui::PushID("recent");
			for (const std::string& name : context.flow->RecentScenes()) {
				auto it = std::find_if(entries_.begin(), entries_.end(), [&](const SceneCatalog::Entry& e) { return e.name == name; });
				if (it != entries_.end()) { DrawSceneItem(context, *it, it->group.empty() ? nullptr : it->group.c_str()); }
			}
			ImGui::PopID();
		}
		ImGui::SeparatorText("全部のシーン");
		if (entries_.empty()) { ImGui::TextDisabled("%s にシーンがありません", SceneCatalog::kFolder); }
		DrawFolder(context, "");
		if (context.inPlay) { ImGui::TextDisabled("再生中: 次のシーンでもゲームは動き続けます"); }
#else
		(void)context;
#endif
	}

	// ===== フォルダ1つ（サブメニューとシーン） =====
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

	// ===== シーン1つの項目（右クリックで起動シーン） =====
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
		ImGui::SetItemTooltip("%s\n右クリック: 起動シーンにする", entry.path.c_str());
		if (context.flow && ImGui::BeginPopupContextItem("startup")) {
			std::string error;
			if (isStartup) {
				if (ImGui::MenuItem("起動シーンをやめる") && !context.flow->SetStartupScene("", &error)) { Log("[Scene] " + error + "\n"); }
			} else if (ImGui::MenuItem("起動シーンにする") && !context.flow->SetStartupScene(entry.name, &error)) {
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

	// ===== 探した文字に合うシーンの一覧 =====
	void SceneMenu::DrawSceneList(const Context& context, bool forOpenWindow) {
#ifdef USE_IMGUI
		const std::string filter = Lower(search_.data());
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
		if (!any) { ImGui::TextDisabled("見つかりません"); }
#else
		(void)context;
		(void)forOpenWindow;
#endif
	}

	//=============================================================================
	// エディタ（ImGui の窓とショートカット）
	//=============================================================================


	namespace {
		SceneMenu::Request g_outsideRequest = SceneMenu::Request::None; // 外（コマンドパレット）からの頼み。次に描く SceneMenu が受ける
	}

	// ===== 外から頼む =====
	void SceneMenu::RequestFromOutside(Request request) { g_outsideRequest = request; }

	// ===== 窓とショートカット =====
	void SceneMenu::DrawPopups(const Context& context) {
#ifdef USE_IMGUI
		// --- ショートカットと外からの頼み ---
		// コマンドパレットからの頼み（ショートカットと同じ所で受ける）
		// std::exchange: 今の値を取り出し、同時に None へ戻す（1回だけ受ける）
		const Request outside = std::exchange(g_outsideRequest, Request::None);
		// ショートカット（文字を打っている間・別の窓が開いている間は効かせない）
		// エフェクトエディタの窓に触っている間は、Ctrl+S などはエフェクトの方に効く
		if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && !EffectEditor::HasFocus()) {
			if ((ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N) || outside == Request::NewScene) && !context.inPlay) {
				nameInput_[0] = '\0';
				nameError_.clear();
				openRequest_ = kNewPopup;
			}
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O) || outside == Request::OpenScene) {
				search_[0] = '\0';
				openSelected_.clear();
				openRequest_ = kOpenPopup;
			}
			if ((ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) || outside == Request::Save) && context.save) {
				if (context.inPlay) { Log("[Scene] not saved: stop Play first\n"); } else { context.save(); }
			}
			if ((ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S) || outside == Request::SaveAs) && !context.inPlay) {
				strncpy_s(nameInput_.data(), nameInput_.size(), SceneCatalog::NameOf(context.currentPath).c_str(), _TRUNCATE);
				nameError_.clear();
				openRequest_ = kSaveAsPopup;
			}
		}

		// --- 頼まれた窓を開く ---
		if (!openRequest_.empty()) {
			if (openRequest_ == kOpenPopup) {
				entries_ = SceneCatalog::List();
				startup_ = context.flow ? context.flow->StartupScene() : std::string();
			}
			ImGui::OpenPopup(openRequest_.c_str());
			openRequest_.clear();
		}

		// --- 保存の確認 ---
		if (ImGui::BeginPopupModal(kUnsavedPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			ImGui::Text("%s に保存していない変更があります。", SceneCatalog::NameOf(context.currentPath).c_str());
			ImGui::Text("%s前に保存しますか？", pendingWhat_.c_str());
			ImGui::Spacing();
			if (ImGui::Button("保存する", { 120.0f, 0.0f })) {
				// 保存できなかったら進まない（変更を失わないように）
				if (context.save && context.save() && pending_) { pending_(); }
				pending_ = nullptr;
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("保存しない", { 120.0f, 0.0f })) {
				if (pending_) { pending_(); }
				pending_ = nullptr;
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("やめる", { 120.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
				pending_ = nullptr;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		// --- 名前を打つ窓（新しいシーン・別名で保存） ---
		auto nameWindow = [&](const char* popup, const char* action, const std::function<void(const std::string&)>& onAccept) {
			if (!ImGui::BeginPopupModal(popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
			ImGui::TextDisabled("名前（A-Z a-z 0-9 _ -）。フォルダは / で: stages/stage1");
			ImGui::TextDisabled("%s/<名前>.json に保存します", SceneCatalog::kFolder);
			if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
			ImGui::SetNextItemWidth(360.0f);
			const bool entered = ImGui::InputText("##SceneName", nameInput_.data(), nameInput_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
			if (!nameError_.empty()) { ImGui::TextColored({ 1.0f, 0.45f, 0.4f, 1.0f }, "%s", nameError_.c_str()); }
			if (ImGui::Button(action, { 120.0f, 0.0f }) || entered) {
				nameError_ = SceneCatalog::ValidateNewName(nameInput_.data());
				if (nameError_.empty()) {
					ImGui::CloseCurrentPopup();
					onAccept(nameInput_.data());
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("やめる", { 120.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
			ImGui::EndPopup();
		};
		nameWindow(kNewPopup, "作る", [&](const std::string& name) {
			RunAfterSaveCheck(context, name + " を作る", [create = context.createAndOpen, name] {
				std::string error;
				if (create && !create(name, error)) { Log("[Scene] cannot create " + name + ": " + error + "\n"); }
			});
		});
		nameWindow(kSaveAsPopup, "保存する", [&](const std::string& name) {
			std::string error;
			if (context.saveAs && !context.saveAs(name, error)) { Log("[Scene] cannot save as " + name + ": " + error + "\n"); }
		});

		// --- 開く窓 ---
		if (ImGui::BeginPopupModal(kOpenPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
			ImGui::SetNextItemWidth(360.0f);
			ImGui::InputTextWithHint("##OpenSearch", "探す", search_.data(), search_.size());
			ImGui::BeginChild("##OpenList", { 360.0f, 260.0f }, ImGuiChildFlags_Borders);
			DrawSceneList(context, true);
			ImGui::EndChild();
			ImGui::BeginDisabled(openSelected_.empty());
			if (ImGui::Button("開く", { 120.0f, 0.0f })) {
				ImGui::CloseCurrentPopup();
				RequestOpen(context, openSelected_);
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("やめる", { 120.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
			if (context.inPlay) { ImGui::TextDisabled("再生中: 次のシーンでもゲームは動き続けます"); }
			ImGui::EndPopup();
		}

		// 確認の窓は、開く窓を閉じた同じフレームで頼まれることがある。そのときは次のフレームで開く（上の openRequest_）
#else
		(void)context;
#endif
	}
}
