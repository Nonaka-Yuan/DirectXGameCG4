#include "CommandPalette.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstring>

#include "EditorPanels.h"
#include "HelpMenu.h"
#include "RemoteConsole.h"
#include "Base/Logger.h"
#include "Framework/Application.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_internal.h"
#endif

using nlohmann::json;

namespace EwanEngine::CommandPalette {

	namespace {
		struct Owned {
			const void* owner;
			Command command;
		};
		std::vector<Owned> g_commands;

		/// <summary>エンジンの命令の持ち主の印</summary>
		const int kEngineOwner = 0;

		// --- 開いている間の状態 ---
		bool g_open = false;
		/// <summary>開くのは次のフレーム（P を押したフレームの字が検索欄に入らないように）</summary>
		bool g_openNextFrame = false;
		bool g_focusInput = false;
		/// <summary>窓口から入れた検索の文字（開いた後・検索欄の中の写しより後に入れる）</summary>
		std::optional<std::string> g_pendingQuery;
		std::array<char, 256> g_query{}; // 検索欄の文字（ImGui の InputText に渡す箱）
		int g_selected = 0;
		bool g_scrollToSelected = false;

		/// <summary>選んだ命令。フレームの頭で実行する</summary>
		std::string g_pending;
		/// <summary>前の命令の結果（失敗したときだけ、次に開いたときに下の行に出す）</summary>
		std::string g_lastError;

		// 同じ命令を何度も探さずに済むよう、使った順に覚える（このプロセスの間だけ。TomoEngine と同じ）
		constexpr size_t kHistoryMax = 12;
		std::vector<std::string> g_history;

		//=============================================================================
		// 内部の道具（履歴と探し方）
		//=============================================================================


		// ===== 使った命令を履歴の先頭へ =====
		void PushHistory(const std::string& id) {
			std::erase(g_history, id); // std::erase: id と同じ要素を全部取り除く
			g_history.insert(g_history.begin(), id);
			if (g_history.size() > kHistoryMax) { g_history.resize(kHistoryMax); }
		}

		// ===== 最近使った命令ほど上へ（点を下げる） =====
		int HistoryBonus(const std::string& id) {
			for (size_t i = 0; i < g_history.size(); ++i) {
				if (g_history[i] == id) { return i == 0 ? -2 : -1; }
			}
			return 0;
		}

		// ===== 英字を小文字にする =====
		std::string Lower(std::string_view text) {
			std::string out(text);
			for (char& c : out) { if (c >= 'A' && c <= 'Z') { c = static_cast<char>(c - 'A' + 'a'); } }
			return out;
		}

		// ===== 1語の当たり方の点 =====
		/// <summary>
		/// 1語の当たり方（小さいほど上）。無ければ -1。頭から = 0、区切りの後 = 1、途中 = 2（TomoEngine の PaletteMatchScore と同じ考え方）
		/// </summary>
		int WordScore(const std::string& textLower, const std::string& word) {
			const size_t at = textLower.find(word);
			if (at == std::string::npos) { return -1; }
			if (at == 0) { return 0; }
			const char previous = textLower[at - 1];
			if (previous == ' ' || previous == '.' || previous == '_' || previous == '/' || previous == '(') { return 1; }
			return 2;
		}

		// ===== 命令の当たり方の点 =====
		/// <summary>空白で分けた語が全部どこかに入っていれば、いちばん悪い語の点。1つでも無ければ -1</summary>
		int MatchScore(const Command& command, const std::vector<std::string>& words) {
			const std::array<std::string, 3> fields = { Lower(command.label), Lower(command.id), Lower(command.category) };
			int worst = 0;
			for (const std::string& word : words) {
				int best = -1;
				for (int i = 0; i < static_cast<int>(fields.size()); ++i) {
					const int score = WordScore(fields[i], word);
					// 見える名前で当たるのを先に（id・分類は 1 つ下げる）
					if (score >= 0) { best = best < 0 ? score + i : (std::min)(best, score + i); }
				}
				if (best < 0) { return -1; }
				worst = (std::max)(worst, best);
			}
			return worst;
		}

		// ===== 検索の文字を空白で語に分ける =====
		std::vector<std::string> SplitWords(const std::string& query) {
			std::vector<std::string> words;
			std::string current;
			for (char c : Lower(query)) {
				if (c == ' ') {
					if (!current.empty()) { words.push_back(current); current.clear(); }
				} else {
					current += c;
				}
			}
			if (!current.empty()) { words.push_back(current); }
			return words;
		}

		// ===== 命令が今使えるか =====
		bool IsEnabled(const Command& command) { return !command.enabled || command.enabled(); }

		// ===== 候補を当たり方の順に並べる =====
		/// <summary>候補を並べる。打っていなければ、使った順 → 表の順</summary>
		std::vector<Command> Candidates(const std::string& query) {
			const std::vector<Command> all = All();
			const std::vector<std::string> words = SplitWords(query);
			struct Scored {
				int score;
				size_t order;
				const Command* command;
			};
			std::vector<Scored> scored;
			for (size_t i = 0; i < all.size(); ++i) {
				const int match = words.empty() ? 3 : MatchScore(all[i], words);
				if (match < 0) { continue; }
				scored.push_back({ match + HistoryBonus(all[i].id), i, &all[i] });
			}
			std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
				return a.score != b.score ? a.score < b.score : a.order < b.order;
			});
			std::vector<Command> result;
			for (const Scored& s : scored) { result.push_back(*s.command); }
			return result;
		}

		//=============================================================================
		// 命令を載せる
		//=============================================================================


		// ===== エンジンの命令をパレットに載せる =====
		void RegisterEngineCommands() {
			Register(&kEngineOwner, {
				.id = "engine.restart", .label = "ゲームを作り直す", .category = "エンジン",
				.run = [] { RequestRestartGame(); },
			});
			Register(&kEngineOwner, {
				.id = "layout.restore", .label = "テンプレの配置に戻す", .category = "パネル",
				.run = [] { EditorPanels::RequestRestoreLayoutTemplate(); },
				.enabled = [] { return EditorPanels::HasLayoutTemplate(); },
			});
			Register(&kEngineOwner, {
				.id = "layout.save", .label = "今の配置をテンプレにする", .category = "パネル",
				.run = [] { EditorPanels::RequestSaveLayoutTemplate(); },
			});
		}

		// ===== 窓口の命令（palette.* と editor.*）を載せる =====
		void RegisterRemoteCommands() {
			using Result = std::optional<json>;
			RemoteConsole::Register("palette.list", "commands the command palette lists (id, label, category, shortcut, enabled). args: {query?} (filtered and ordered like the palette)",
				[](const json& args, uint64_t) -> Result {
					json list = json::array();
					for (const Command& c : Candidates(args.value("query", std::string()))) {
						list.push_back({ { "id", c.id }, { "label", c.label }, { "category", c.category }, { "shortcut", c.shortcut }, { "enabled", IsEnabled(c) } });
					}
					return list;
				});
			RemoteConsole::Register("palette.run", "run a command palette command now (same as choosing it). args: {id}",
				[](const json& args, uint64_t) -> Result {
					std::string error;
					const std::string id = args.at("id").get<std::string>();
					if (!Run(id, &error)) { throw std::runtime_error(error); }
					return json{ { "ran", id } };
				});
			RemoteConsole::Register("palette.show", "open or close the command palette (Debug draws it). args: {visible?: bool, query?} (omit to read)",
				[](const json& args, uint64_t) -> Result {
					if (args.contains("visible")) {
						if (args["visible"].get<bool>()) { Open(); } else { Close(); }
					}
					if (args.contains("query")) {
						g_pendingQuery = args["query"].get<std::string>();
					}
					return json{ { "visible", g_open || g_openNextFrame }, { "query", g_pendingQuery.value_or(g_query.data()) } };
				});
			RemoteConsole::Register("editor.layout", "the panel layout template (engine resources/templates/editor_layout.ini). args: {save?: true (write the current layout), restore?: true (go back to it)} (omit to read)",
				[](const json& args, uint64_t) -> Result {
					if (args.value("save", false)) { EditorPanels::RequestSaveLayoutTemplate(); }
					if (args.value("restore", false)) { EditorPanels::RequestRestoreLayoutTemplate(); }
					// 窓口の命令はフレームの頭（NewFrame の前）で動くので、その場でしてよい
					std::string error;
					EditorPanels::ApplyLayoutRequests(&error);
					if (!error.empty()) { throw std::runtime_error(error); }
					return json{ { "template", EditorPanels::LayoutTemplatePath() }, { "exists", EditorPanels::HasLayoutTemplate() } };
				});
			RemoteConsole::Register("editor.panel","list the editor panels, or open / close one (Debug). args: {name?, open?: bool} (open also brings it to the front)",
				[](const json& args, uint64_t) -> Result {
					if (args.contains("name") && args.contains("open")) {
						const std::string name = args["name"].get<std::string>();
						if (args["open"].get<bool>()) { EditorPanels::Open(name); } else { EditorPanels::Close(name); }
					}
					json list = json::array();
					for (const EditorPanels::Info& info : EditorPanels::List()) {
						list.push_back({ { "name", info.name }, { "open", info.open }, { "closable", info.closable } });
					}
					return list;
				});
		}
	}

	//=============================================================================
	// 命令の表
	//=============================================================================


	// ===== 命令を足す =====
	void Register(const void* owner, Command command) {
		// std::erase_if: 条件に合う要素を全部取り除く（同じ id の古い命令を消す）
		std::erase_if(g_commands, [&](const Owned& o) { return o.command.id == command.id; });
		g_commands.push_back({ owner, std::move(command) });
	}

	// ===== 持ち主の命令を全部外す =====
	void UnregisterOwner(const void* owner) {
		std::erase_if(g_commands, [&](const Owned& o) { return o.owner == owner; }); // 持ち主が同じ物を全部取り除く
	}

	// ===== 窓口の命令をその場で呼ぶ =====
	std::optional<json> Call(const std::string& name, const json& args) {
		const uint64_t request = RemoteConsole::Invoke(name, args);
		std::optional<RemoteConsole::LocalResult> result = RemoteConsole::TakeLocal(request);
		if (!result) { return json(); } // あとで答える命令（答えは待たない）
		if (!result->ok) {
			g_lastError = name + ": " + result->error;
			Log("[Palette] " + g_lastError + "\n");
			return std::nullopt;
		}
		return std::move(result->value);
	}

	// ===== 窓口の命令を呼ぶ run を作る =====
	std::function<void()> Remote(std::string name, json args) {
		return [name = std::move(name), args = std::move(args)] { Call(name, args); };
	}

	// ===== 並ぶ命令の全部 =====
	std::vector<Command> All() {
		std::vector<Command> all;
		for (const Owned& o : g_commands) { all.push_back(o.command); }
		// パネル（表から毎回作る。閉じた物も出す）
		for (const EditorPanels::Info& panel : EditorPanels::List()) {
			const std::string name = panel.name;
			all.push_back({
				.id = "panel." + name, .label = name + (panel.open ? " を前に出す" : " を出す"), .category = "パネル",
				.run = [name] { EditorPanels::Open(name); },
			});
		}
		// 手引きの章（ファイルを読むので、打っているときだけ。空のときに毎フレーム読まない）
		return all;
	}

	// ===== id の命令をすぐ実行する =====
	bool Run(const std::string& id, std::string* error) {
		std::vector<Command> all = All();
		if (id.starts_with("help.")) {
			const std::string title = id.substr(5);
			if (HelpMenu::OpenChapter(title)) { PushHistory(id); return true; }
		}
		auto it = std::find_if(all.begin(), all.end(), [&](const Command& c) { return c.id == id; });
		if (it == all.end()) {
			if (error) { *error = "no palette command: " + id; }
			return false;
		}
		if (!IsEnabled(*it)) {
			if (error) { *error = "not available now: " + id; }
			return false;
		}
		PushHistory(id);
		g_lastError.clear();
		it->run();
		if (!g_lastError.empty()) {
			if (error) { *error = g_lastError; }
			return false;
		}
		return true;
	}

	//=============================================================================
	// 開く・閉じる
	//=============================================================================


	// ===== 開く =====
	void Open() {
		if (g_open) { g_focusInput = true; return; }
		g_openNextFrame = true;
	}

	// ===== 閉じる =====
	void Close() {
		g_open = false;
		g_openNextFrame = false;
	}

	// ===== 開いていれば閉じ、閉じていれば開く =====
	void Toggle() {
		if (g_open || g_openNextFrame) { Close(); } else { Open(); }
	}

	// ===== 開いているか =====
	bool IsOpen() { return g_open || g_openNextFrame; }

	//=============================================================================
	// 初期化・毎フレーム
	//=============================================================================


	// ===== 初期化 =====
	void Initialize() {
		RegisterEngineCommands();
		RegisterRemoteCommands();
	}

	// ===== 選んだ命令をフレームの頭で実行する =====
	void RunPending() {
		if (g_pending.empty()) { return; }
		const std::string id = std::move(g_pending);
		g_pending.clear();
		std::string error;
		if (!Run(id, &error)) {
			g_lastError = error;
			Log("[Palette] " + error + "\n");
		}
	}

	//=============================================================================
	// 描画（ImGui）
	//=============================================================================


	// ===== パレットの窓を描く =====
	void Draw() {
#ifdef USE_IMGUI
		// --- 開く・窓口から入れた検索の文字 ---
		if (g_openNextFrame) {
			g_openNextFrame = false;
			g_open = true;
			g_query[0] = '\0';
			g_selected = 0;
			g_focusInput = true;
		}
		if (!g_open) { return; }
		if (g_pendingQuery) {
			strncpy_s(g_query.data(), g_query.size(), g_pendingQuery->c_str(), _TRUNCATE);
			g_pendingQuery.reset();
			g_selected = 0;
			// 打っている最中の検索欄は自分の写しを持つので、いったん外してから入れ直す
			ImGui::ClearActiveID();
			g_focusInput = true;
		}

		// --- 窓を開く ---
		// メインの画面の上の真ん中に重ねる（VSCode・TomoEngine と同じ）
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float width = (std::min)(640.0f, viewport->WorkSize.x - 40.0f);
		ImGui::SetNextWindowPos({ viewport->WorkPos.x + (viewport->WorkSize.x - width) * 0.5f, viewport->WorkPos.y + 60.0f });
		ImGui::SetNextWindowSize({ width, 0.0f });
		ImGui::SetNextWindowViewport(viewport->ID);
		if (g_focusInput) { ImGui::SetNextWindowFocus(); }
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
			| ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;
		if (!ImGui::Begin("##CommandPalette", nullptr, flags)) {
			ImGui::End();
			return;
		}

		// --- 検索欄と候補 ---
		if (g_focusInput) {
			ImGui::SetKeyboardFocusHere();
			g_focusInput = false;
		}
		ImGui::SetNextItemWidth(-FLT_MIN);
		const bool enter = ImGui::InputTextWithHint("##PaletteQuery", "命令・パネルを探す（例: 保存 / hier / 再生）",
			g_query.data(), g_query.size(), ImGuiInputTextFlags_EnterReturnsTrue);
		if (ImGui::IsItemEdited()) { g_selected = 0; g_scrollToSelected = true; }

		std::vector<Command> candidates = Candidates(g_query.data());
		// 打っているときだけ、手引きの章も探す（ファイルを読むので）
		if (g_query[0] != '\0') {
			const std::vector<std::string> words = SplitWords(g_query.data());
			for (const std::string& title : HelpMenu::ChapterTitles()) {
				Command chapter{ .id = "help." + title, .label = "手引き: " + title, .category = "ヘルプ" };
				if (MatchScore(chapter, words) >= 0) { candidates.push_back(std::move(chapter)); }
			}
		}
		const int count = static_cast<int>(candidates.size());

		// 上下で選ぶ（検索欄に字を打ったまま届く）
		if (count > 0) {
			if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) { g_selected = (g_selected + 1) % count; g_scrollToSelected = true; }
			if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) { g_selected = (g_selected - 1 + count) % count; g_scrollToSelected = true; }
		}
		g_selected = count == 0 ? 0 : (std::clamp)(g_selected, 0, count - 1);

		// --- 候補の一覧 ---
		std::string chosen;
		ImGui::Separator();
		const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
		ImGui::BeginChild("##PaletteList", { 0.0f, (std::min)(static_cast<float>((std::max)(count, 1)), 14.0f) * lineHeight + 4.0f });
		for (int i = 0; i < count; ++i) {
			const Command& c = candidates[i];
			const bool enabled = IsEnabled(c);
			ImGui::PushID(i);
			ImGui::BeginDisabled(!enabled);
			if (ImGui::Selectable(c.label.c_str(), i == g_selected, ImGuiSelectableFlags_AllowOverlap) && enabled) { chosen = c.id; }
			ImGui::EndDisabled();
			if (i == g_selected && g_scrollToSelected) { ImGui::SetScrollHereY(); g_scrollToSelected = false; }
			// 右に寄せて、キーと分類
			const std::string right = c.shortcut.empty() ? c.category : c.shortcut + "    " + c.category;
			ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(right.c_str()).x);
			ImGui::TextDisabled("%s", right.c_str());
			ImGui::PopID();
		}
		if (count == 0) { ImGui::TextDisabled("見つかりません"); }
		ImGui::EndChild();

		if (!g_lastError.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{ 1.0f, 0.6f, 0.3f, 1.0f });
			ImGui::TextWrapped("前の命令が失敗: %s", g_lastError.c_str());
			ImGui::PopStyleColor();
		}
		ImGui::TextDisabled("↑↓ で選ぶ・Enter で実行・Esc で閉じる");

		// --- 選んだ命令を預ける・閉じる ---
		if (enter && count > 0 && IsEnabled(candidates[g_selected])) { chosen = candidates[g_selected].id; }
		const bool clickedOutside = !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
		if (!chosen.empty()) {
			// 実行は次のフレームの頭（ImGui を描いている途中で構造を変えない）
			g_pending = chosen;
			g_open = false;
		} else if (ImGui::IsKeyPressed(ImGuiKey_Escape) || clickedOutside) {
			g_open = false;
		}
		ImGui::End();
#endif
	}
}
