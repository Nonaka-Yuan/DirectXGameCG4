#include "GameFlowEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "GameState.h"
#include "SceneCatalog.h"
#include "SceneFlow.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;

namespace EwanEngine {

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	namespace {
		/// <summary>載せる窓口の命令の名前（壊すときにこの表を回して外す）</summary>
		constexpr std::array<const char*, 1> kCommandNames = { "flow.editor" };
	}

	// ===== 作る（窓口の命令を載せる） =====
	GameFlowEditor::GameFlowEditor() {
		RemoteConsole::Register("flow.editor", "show or hide the Game Flow Editor window (Debug). args: {visible}", [this](const json& args, uint64_t) -> std::optional<json> {
			Show(args.value("visible", true));
			return json{ { "visible", visible_ } };
			});
	}

	// ===== 壊す（窓口の命令を外す） =====
	GameFlowEditor::~GameFlowEditor() {
		for (const char* name : kCommandNames) { RemoteConsole::Unregister(name); }
	}

	//=============================================================================
	// 出す・読み直す・保存
	//=============================================================================


	// ===== 窓を出す・隠す =====
	void GameFlowEditor::Show(bool visible) {
		if (visible && !visible_) { Reload(); }
		visible_ = visible;
	}

	// ===== 今の表から読み直す =====
	void GameFlowEditor::Reload() {
		graph_ = GameFlow::Get();
		problems_ = GameFlow::Validate(graph_);
		sceneNames_.clear();
		for (const SceneCatalog::Entry& e : SceneCatalog::List()) { if (!e.duplicate) { sceneNames_.push_back(e.name); } }
		SceneFlow* flow = SceneFlow::Active();
		startup_ = flow ? flow->StartupScene() : std::string();
		selectedNode_ = selectedExit_ = draggingNode_ = linkFrom_ = linkExit_ = -1;
		changed_ = false;
	}

	// ===== ファイルに保存して確かめ直す =====
	void GameFlowEditor::Commit() {
		std::string error;
		if (!GameFlow::Save(graph_, &error)) { ReportProblem("[Flow] " + error + "\n"); }
		problems_ = GameFlow::Validate(graph_);
	}

	//=============================================================================
	// 編集
	//=============================================================================


	// ===== シーンの箱を探す =====
	int GameFlowEditor::FindNode(const std::string& scene) const {
		for (size_t i = 0; i < graph_.nodes.size(); ++i) { if (graph_.nodes[i].scene == scene) { return static_cast<int>(i); } }
		return -1;
	}

	// ===== 箱を置く =====
	void GameFlowEditor::AddNode(const std::string& scene, MyMath::Vector2 position) {
		if (FindNode(scene) >= 0) { return; }
		graph_.nodes.push_back({ scene, position });
		selectedNode_ = static_cast<int>(graph_.nodes.size()) - 1;
		selectedExit_ = -1;
		changed_ = true;
	}

	// ===== 箱を外す（つながった線も） =====
	void GameFlowEditor::RemoveNode(int index) {
		if (index < 0 || index >= static_cast<int>(graph_.nodes.size())) { return; }
		const std::string scene = graph_.nodes[index].scene;
		graph_.nodes.erase(graph_.nodes.begin() + index);
		// このシーンから出る線・入る線も消す（どこにもつながらない線を残さない）
		// std::erase_if: 条件に合う要素を全部取り除く
		std::erase_if(graph_.exits, [&](const GameFlow::Exit& e) { return e.from == scene || e.to == scene; });
		selectedNode_ = selectedExit_ = -1;
		changed_ = true;
	}

	// ===== 出口を足す（空いている名前で） =====
	int GameFlowEditor::AddExit(const std::string& from, const std::string& to) {
		// 名前は同じシーンの中で重ならないように
		auto used = [&](const std::string& name) {
			return std::any_of(graph_.exits.begin(), graph_.exits.end(), [&](const GameFlow::Exit& e) { return e.from == from && e.name == name; });
			};
		std::string name = "next";
		for (int n = 2; used(name); ++n) { name = "next" + std::to_string(n); }
		GameFlow::Exit exit;
		exit.from = from;
		exit.name = name;
		exit.to = to;
		graph_.exits.push_back(exit);
		changed_ = true;
		return static_cast<int>(graph_.exits.size()) - 1;
	}

	// ===== 出口を消す =====
	void GameFlowEditor::RemoveExit(int index) {
		if (index < 0 || index >= static_cast<int>(graph_.exits.size())) { return; }
		graph_.exits.erase(graph_.exits.begin() + index);
		selectedExit_ = -1;
		changed_ = true;
	}

	// ===== 起動シーンにする =====
	void GameFlowEditor::SetStartup(const std::string& scene) {
		SceneFlow* flow = SceneFlow::Active();
		if (!flow) { return; }
		std::string error;
		if (!flow->SetStartupScene(scene, &error)) { Log("[Flow] cannot set the startup scene: " + error + "\n"); }
		startup_ = flow->StartupScene();
	}

#ifdef USE_IMGUI
	//=============================================================================
	// エディタ（ImGui）の道具
	//=============================================================================


	namespace {
		constexpr float kNodeWidth = 200.0f;
		constexpr float kHeaderHeight = 26.0f;
		constexpr float kRowHeight = 22.0f;
		constexpr float kPinRadius = 5.0f;
		constexpr float kGrid = 32.0f;

		/// <summary>キャンバスの箱1つの、画面の上の場所</summary>
		struct NodeBox {
			ImVec2 min;
			ImVec2 max;
			/// <summary>入口（左。線が入る所）</summary>
			ImVec2 input;
			/// <summary>この箱から出る出口の番号（graph_.exits の）。行の並び</summary>
			std::vector<int> exits;
		};

		// ===== 点をずらす =====
		// imgui.h は IMGUI_DEFINE_MATH_OPERATORS を付けていないので、足し算は自分で
		ImVec2 Add(ImVec2 a, float x, float y) { return ImVec2(a.x + x, a.y + y); }

		// ===== 点が四角の中か =====
		bool Inside(ImVec2 p, ImVec2 min, ImVec2 max) { return p.x >= min.x && p.y >= min.y && p.x < max.x && p.y < max.y; }

		// ===== 2点の距離 =====
		float Distance(ImVec2 a, ImVec2 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

		// ===== 出口の線を描く =====
		/// <summary>線（右の出口から、左の入口へ）と、先の矢印</summary>
		void DrawLink(ImDrawList* draw, ImVec2 from, ImVec2 to, ImU32 color, float thickness) {
			if (to.x >= from.x + 40.0f) {
				// 右へ進む線: 横に出て横から入る
				const float bend = (std::max)((to.x - from.x) * 0.5f, 60.0f);
				draw->AddBezierCubic(from, Add(from, bend, 0.0f), Add(to, -bend, 0.0f), to, color, thickness);
			} else {
				// 左へ戻る線: 横に広げると大きく回り込んで画面の外へ出るので、箱の下をくぐる U の字にする
				const float drop = (std::max)(from.y, to.y) + 90.0f;
				draw->AddBezierCubic(from, ImVec2(from.x + 90.0f, drop), ImVec2(to.x - 90.0f, drop), to, color, thickness);
			}
			draw->AddTriangleFilled(Add(to, -10.0f, -5.0f), Add(to, -10.0f, 5.0f), to, color);
		}

		// ===== 文字の欄 =====
		/// <summary>std::string の文字の欄。打つたびに value を書き換え、変わったら true</summary>
		bool InputString(const char* label, std::string& value) {
			std::array<char, 128> buffer{};
			strncpy_s(buffer.data(), buffer.size(), value.c_str(), _TRUNCATE);
			if (!ImGui::InputText(label, buffer.data(), buffer.size())) { return false; }
			value = buffer.data();
			return true;
		}

		// ===== 初期値の欄 =====
		/// <summary>型に合わせた初期値の欄。変わったら true</summary>
		bool DrawDefault(GameFlow::Value& value) {
			json& v = value.defaultValue;
			if (value.type == "int") {
				int x = v.is_number() ? v.get<int>() : 0;
				if (ImGui::InputInt("##default", &x, 0, 0)) { v = x; return true; }
				return false;
			}
			if (value.type == "float") {
				float x = v.is_number() ? v.get<float>() : 0.0f;
				if (ImGui::InputFloat("##default", &x)) { v = x; return true; }
				return false;
			}
			if (value.type == "bool") {
				bool x = v.is_boolean() && v.get<bool>();
				if (ImGui::Checkbox("##default", &x)) { v = x; return true; }
				return false;
			}
			std::string x = v.is_string() ? v.get<std::string>() : std::string();
			if (InputString("##default", x)) { v = x; return true; }
			return false;
		}
	}

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== メニューバーの Game =====
	void GameFlowEditor::DrawMainMenu() {
		if (!ImGui::BeginMenu("Game")) { return; }
		if (ImGui::MenuItem("Game Flow Editor", nullptr, visible_)) { Show(!visible_); }
		ImGui::SetItemTooltip("シーンのつながり（出口）と、シーンをまたぐ値を描きます（resources/game_flow.json）");
		ImGui::EndMenu();
	}

	// ===== 窓 =====
	void GameFlowEditor::DrawImGui() {
		// --- 触り終わったら保存 ---
		// 変えた値は、触り終わってから1回だけ保存する（文字を打っている間・ドラッグの間は書かない）
		if (changed_ && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			changed_ = false;
			Commit();
		}
		if (!visible_) { return; }

		// --- 帯・キャンバス・右の欄 ---
		ImGui::SetNextWindowSize(ImVec2(1100, 640), ImGuiCond_FirstUseEver);
		bool open = true;
		if (ImGui::Begin("Game Flow Editor###GameFlowEditor", &open)) {
			DrawToolbar();
			constexpr float kSideWidth = 340.0f;
			ImGui::BeginChild("##canvas", ImVec2(-kSideWidth, 0), ImGuiChildFlags_Borders,
				ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			DrawCanvas();
			ImGui::EndChild();
			ImGui::SameLine();
			ImGui::BeginChild("##side", ImVec2(0, 0), ImGuiChildFlags_Borders);
			DrawSidePanel();
			ImGui::EndChild();
		}
		ImGui::End();
		if (!open) { visible_ = false; }
	}

	// ===== 上の帯 =====
	void GameFlowEditor::DrawToolbar() {
		if (ImGui::Button("シーンを全部置く")) {
			// まだ置いていないシーンを、今の箱の下に横に並べる
			float y = 40.0f;
			for (const GameFlow::Node& node : graph_.nodes) { y = (std::max)(y, node.position.y + 160.0f); }
			float x = 40.0f;
			for (const std::string& name : sceneNames_) {
				if (FindNode(name) >= 0) { continue; }
				AddNode(name, { x, y });
				x += kNodeWidth + 60.0f;
				if (x > 1000.0f) { x = 40.0f; y += 140.0f; }
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("ファイルから読み直す")) {
			GameFlow::Load();
			Reload();
		}
		ImGui::SetItemTooltip("手で書き換えた game_flow.json を読み直します");
		ImGui::SameLine();
		if (ImGui::Button("原点へ")) { scrollX_ = scrollY_ = 0.0f; }
		ImGui::SameLine();
		SceneFlow* flow = SceneFlow::Active();
		ImGui::TextDisabled("今のシーン: %s", flow ? flow->CurrentName().c_str() : "-");
		ImGui::TextDisabled("右クリック: シーンを置く・箱のメニュー　右ドラッグ: 見回す　右の点から引く: 出口　変えるとすぐ %s に保存", GameFlow::kPath);
	}

	// ===== 箱と線のキャンバス =====
	void GameFlowEditor::DrawCanvas() {
		// --- キャンバスの場所とマウス ---
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImGuiIO& io = ImGui::GetIO();
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 size = ImGui::GetContentRegionAvail();
		if (size.x < 1.0f || size.y < 1.0f) { return; }
		const ImVec2 end = Add(origin, size.x, size.y);

		// キャンバス全体を1つのボタンにしてマウスを受ける（窓がドラッグで動かないように）。箱の当たりは下で自分で調べる
		ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();
		const ImVec2 mouse = io.MousePos;
		// グラフの (0, 0) の、画面の上の場所
		const ImVec2 offset = Add(origin, scrollX_, scrollY_);

		// --- 箱の場所 ---
		std::vector<NodeBox> boxes(graph_.nodes.size());
		for (size_t i = 0; i < graph_.nodes.size(); ++i) {
			NodeBox& box = boxes[i];
			const GameFlow::Node& node = graph_.nodes[i];
			for (size_t e = 0; e < graph_.exits.size(); ++e) {
				if (graph_.exits[e].from == node.scene) { box.exits.push_back(static_cast<int>(e)); }
			}
			box.min = Add(offset, node.position.x, node.position.y);
			// 頭 ＋ 出口の行 ＋「+ 新しい出口」の行
			box.max = Add(box.min, kNodeWidth, kHeaderHeight + kRowHeight * static_cast<float>(box.exits.size() + 1) + 4.0f);
			box.input = Add(box.min, 0.0f, kHeaderHeight * 0.5f);
		}
		auto rowTop = [](const NodeBox& box, size_t row) { return box.min.y + kHeaderHeight + kRowHeight * static_cast<float>(row); };
		auto pinOf = [&](const NodeBox& box, size_t row) { return ImVec2(box.max.x, rowTop(box, row) + kRowHeight * 0.5f); };
		auto rowOf = [](const NodeBox& box, int exitIndex) {
			const auto it = std::find(box.exits.begin(), box.exits.end(), exitIndex);
			return static_cast<size_t>(it - box.exits.begin()); // 無ければ「+ 新しい出口」の行
			};
		auto nodeAt = [&](ImVec2 p) {
			// 後に描いた（上に重なっている）箱から
			for (int i = static_cast<int>(boxes.size()) - 1; i >= 0; --i) { if (Inside(p, boxes[i].min, boxes[i].max)) { return i; } }
			return -1;
			};

		// --- 左ボタンを押した: 出口の点 → 出口の行 → 箱（頭か + の行）→ 空いた所 ---
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			bool handled = false;
			for (size_t i = 0; i < boxes.size() && !handled; ++i) {
				for (size_t row = 0; row <= boxes[i].exits.size(); ++row) {
					if (Distance(mouse, pinOf(boxes[i], row)) <= kPinRadius + 4.0f) {
						// 線を引き始める（今ある出口なら行き先の付け替え、+ の行なら新しい出口）
						linkFrom_ = static_cast<int>(i);
						linkExit_ = row < boxes[i].exits.size() ? boxes[i].exits[row] : -1;
						handled = true;
						break;
					}
				}
			}
			if (!handled) {
				const int hit = nodeAt(mouse);
				if (hit >= 0) {
					const NodeBox& box = boxes[hit];
					const float y = mouse.y - box.min.y - kHeaderHeight;
					const int row = y < 0.0f ? -1 : static_cast<int>(y / kRowHeight);
					if (row >= 0 && row < static_cast<int>(box.exits.size())) {
						selectedExit_ = box.exits[row];
						selectedNode_ = -1;
					} else {
						// 頭か + の行: 箱を選んで、そのままドラッグで動かす
						selectedNode_ = hit;
						selectedExit_ = -1;
						draggingNode_ = hit;
					}
				} else {
					selectedNode_ = selectedExit_ = -1;
				}
			}
		}

		// --- 箱を動かす（保存は離した後の Commit） ---
		if (draggingNode_ >= 0) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && draggingNode_ < static_cast<int>(graph_.nodes.size())) {
				if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
					graph_.nodes[draggingNode_].position.x += io.MouseDelta.x;
					graph_.nodes[draggingNode_].position.y += io.MouseDelta.y;
					changed_ = true;
				}
			} else {
				draggingNode_ = -1;
			}
		}

		// --- 線を引き終えた: 離した所の箱へつなぐ（「どこからでも」には入れない） ---
		if (linkFrom_ >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			const int target = nodeAt(mouse);
			if (target >= 0 && graph_.nodes[target].scene != GameFlow::kAnyScene) {
				const std::string to = graph_.nodes[target].scene;
				if (linkExit_ >= 0) {
					graph_.exits[linkExit_].to = to;
					selectedExit_ = linkExit_;
					changed_ = true;
				} else {
					selectedExit_ = AddExit(graph_.nodes[linkFrom_].scene, to);
				}
				selectedNode_ = -1;
			}
			linkFrom_ = linkExit_ = -1;
		}

		// --- 右ドラッグで見回す。動かさずに離したら、その場所のメニュー ---
		if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 2.0f)) {
			scrollX_ += io.MouseDelta.x;
			scrollY_ += io.MouseDelta.y;
		}
		if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
			const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Right, 0.0f);
			if (std::abs(drag.x) + std::abs(drag.y) < 3.0f) {
				contextNode_ = nodeAt(mouse);
				contextPosition_ = { mouse.x - offset.x, mouse.y - offset.y };
				ImGui::OpenPopup("##flowContext");
			}
		}

		// --- 描く（背景とグリッド → 線 → 箱） ---
		draw->PushClipRect(origin, end, true);
		draw->AddRectFilled(origin, end, IM_COL32(28, 30, 36, 255));
		for (float x = std::fmod(scrollX_, kGrid); x < size.x; x += kGrid) { draw->AddLine(Add(origin, x, 0.0f), Add(origin, x, size.y), IM_COL32(255, 255, 255, 14)); }
		for (float y = std::fmod(scrollY_, kGrid); y < size.y; y += kGrid) { draw->AddLine(Add(origin, 0.0f, y), Add(origin, size.x, y), IM_COL32(255, 255, 255, 14)); }

		// 線（箱より先に描いて、箱の下に入れる）
		const GameFlow::Exit* last = GameFlow::LastTaken();
		for (size_t i = 0; i < boxes.size(); ++i) {
			for (size_t row = 0; row < boxes[i].exits.size(); ++row) {
				const GameFlow::Exit& exit = graph_.exits[boxes[i].exits[row]];
				const int target = FindNode(exit.to);
				if (target < 0) { continue; } // 行き先を置いていない（行には名前が出る）
				const bool selected = boxes[i].exits[row] == selectedExit_;
				const bool taken = last && last->from == exit.from && last->name == exit.name;
				const ImU32 color = selected ? IM_COL32(255, 255, 255, 255) : taken ? IM_COL32(90, 200, 255, 255) : IM_COL32(160, 166, 182, 200);
				DrawLink(draw, pinOf(boxes[i], row), boxes[target].input, color, selected || taken ? 3.0f : 1.8f);
			}
		}
		if (linkFrom_ >= 0 && linkFrom_ < static_cast<int>(boxes.size())) {
			const NodeBox& box = boxes[linkFrom_];
			DrawLink(draw, pinOf(box, rowOf(box, linkExit_)), mouse, IM_COL32(255, 220, 120, 255), 2.0f);
		}

		// 箱
		SceneFlow* flow = SceneFlow::Active();
		const std::string current = flow ? flow->CurrentName() : std::string();
		for (size_t i = 0; i < boxes.size(); ++i) {
			const NodeBox& box = boxes[i];
			const GameFlow::Node& node = graph_.nodes[i];
			const bool any = node.scene == GameFlow::kAnyScene;
			const bool missing = !any && std::find(sceneNames_.begin(), sceneNames_.end(), node.scene) == sceneNames_.end();
			const ImU32 header = any ? IM_COL32(110, 80, 150, 255) : missing ? IM_COL32(150, 60, 60, 255) : IM_COL32(56, 88, 130, 255);

			draw->AddRectFilled(box.min, box.max, IM_COL32(44, 47, 56, 245), 6.0f);
			draw->AddRectFilled(box.min, ImVec2(box.max.x, box.min.y + kHeaderHeight), header, 6.0f, ImDrawFlags_RoundCornersTop);
			// 今のシーンは水色の枠（再生中に移ると、ここが動く）・選んでいる箱は白
			if (!any && node.scene == current) { draw->AddRect(Add(box.min, -3.0f, -3.0f), Add(box.max, 3.0f, 3.0f), IM_COL32(90, 200, 255, 255), 8.0f, 0, 3.0f); }
			if (static_cast<int>(i) == selectedNode_) { draw->AddRect(box.min, box.max, IM_COL32_WHITE, 6.0f, 0, 1.5f); }
			if (!any) { draw->AddCircleFilled(box.input, kPinRadius, IM_COL32(170, 175, 190, 255)); }

			draw->PushClipRect(box.min, box.max, true);
			const std::string title = any ? std::string("どこからでも") : node.scene + (missing ? "（見つからない）" : "");
			draw->AddText(Add(box.min, 10.0f, 5.0f), IM_COL32_WHITE, title.c_str());
			if (!any && node.scene == startup_) {
				const float width = ImGui::CalcTextSize("Start").x;
				draw->AddText(ImVec2(box.max.x - width - 10.0f, box.min.y + 5.0f), IM_COL32(140, 230, 140, 255), "Start");
			}
			for (size_t row = 0; row < box.exits.size(); ++row) {
				const GameFlow::Exit& exit = graph_.exits[box.exits[row]];
				const float top = rowTop(box, row);
				if (box.exits[row] == selectedExit_) {
					draw->AddRectFilled(ImVec2(box.min.x + 2.0f, top), ImVec2(box.max.x - 2.0f, top + kRowHeight), IM_COL32(80, 120, 170, 120));
				}
				const std::string text = exit.name + "  → " + exit.to + (exit.resetValues ? "（値を戻す）" : "");
				draw->AddText(ImVec2(box.min.x + 10.0f, top + 3.0f), IM_COL32(220, 222, 230, 255), text.c_str());
			}
			draw->AddText(ImVec2(box.min.x + 10.0f, rowTop(box, box.exits.size()) + 3.0f), IM_COL32(140, 145, 155, 255), "+ 新しい出口");
			draw->PopClipRect();

			// 出口の点（箱の右の縁。切り抜きの外に半分出す）
			for (size_t row = 0; row < box.exits.size(); ++row) { draw->AddCircleFilled(pinOf(box, row), kPinRadius, IM_COL32(170, 175, 190, 255)); }
			draw->AddCircle(pinOf(box, box.exits.size()), kPinRadius, IM_COL32(170, 175, 190, 255), 0, 1.5f);
		}
		if (graph_.nodes.empty()) {
			draw->AddText(Add(origin, 16.0f, 16.0f), IM_COL32(170, 175, 190, 255), "右クリックでシーンを置きます（上の「シーンを全部置く」でも）");
		}
		draw->PopClipRect();

		// --- 右クリックのメニュー ---
		if (ImGui::BeginPopup("##flowContext")) {
			if (contextNode_ >= 0 && contextNode_ < static_cast<int>(graph_.nodes.size())) {
				const std::string scene = graph_.nodes[contextNode_].scene;
				const bool any = scene == GameFlow::kAnyScene;
				ImGui::TextDisabled("%s", any ? "どこからでも" : scene.c_str());
				if (!any && ImGui::MenuItem("起動シーンにする", nullptr, scene == startup_)) { SetStartup(scene); }
				if (ImGui::MenuItem("グラフから外す")) { RemoveNode(contextNode_); }
			} else {
				ImGui::TextDisabled("シーンを置く");
				bool placedAll = true;
				for (const std::string& name : sceneNames_) {
					if (FindNode(name) >= 0) { continue; }
					placedAll = false;
					if (ImGui::MenuItem(name.c_str())) { AddNode(name, contextPosition_); }
				}
				if (placedAll) { ImGui::TextDisabled("（全部置いてあります）"); }
				ImGui::Separator();
				if (ImGui::MenuItem("どこからでも", nullptr, false, FindNode(GameFlow::kAnyScene) < 0)) { AddNode(GameFlow::kAnyScene, contextPosition_); }
				ImGui::SetItemTooltip("ここから出る出口は、どのシーンからでも使えます（タイトルへ戻る・ゲームオーバーなど）");
			}
			ImGui::EndPopup();
		}
	}

	// ===== 右の欄 =====
	void GameFlowEditor::DrawSidePanel() {
		if (!problems_.empty()) {
			ImGui::SeparatorText("直してほしい所");
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.45f, 1.0f));
			for (const std::string& p : problems_) { ImGui::TextWrapped("%s", p.c_str()); }
			ImGui::PopStyleColor();
		}
		if (selectedExit_ >= 0 && selectedExit_ < static_cast<int>(graph_.exits.size())) {
			DrawExitFields(selectedExit_);
		} else if (selectedNode_ >= 0 && selectedNode_ < static_cast<int>(graph_.nodes.size())) {
			DrawNodeFields(selectedNode_);
		} else {
			ImGui::SeparatorText("使い方");
			ImGui::TextWrapped("箱はシーン、線は出口です。箱の右の点から別の箱へ引くと出口ができます。C# で Scene.Exit(\"出口の名前\") と書くと、その線の行き先へ移ります。");
		}
		ImGui::Spacing();
		DrawValues();
	}

	// ===== 選んだ箱の欄 =====
	void GameFlowEditor::DrawNodeFields(int index) {
		const std::string scene = graph_.nodes[index].scene;
		const bool any = scene == GameFlow::kAnyScene;
		ImGui::SeparatorText(any ? "どこからでも" : "シーン");
		if (any) {
			ImGui::TextWrapped("ここから出る出口は、どのシーンからでも使えます。同じ名前の出口がそのシーンにもあれば、そちらが先です。");
		} else {
			ImGui::TextUnformatted(scene.c_str());
			if (scene == startup_) { ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), "起動シーン（game.json の startScene）"); } else if (ImGui::Button("起動シーンにする")) { SetStartup(scene); }
		}
		if (ImGui::Button("グラフから外す")) { RemoveNode(index); }
		ImGui::SetItemTooltip("このシーンから出る線・入る線も消えます（シーンのファイルは消しません）");
	}

	// ===== 選んだ出口の欄 =====
	void GameFlowEditor::DrawExitFields(int index) {
		// --- 名前と行き先 ---
		GameFlow::Exit& exit = graph_.exits[index];
		ImGui::SeparatorText("出口");
		ImGui::Text("%s から", exit.from == GameFlow::kAnyScene ? "どこからでも" : exit.from.c_str());
		if (InputString("名前", exit.name)) { changed_ = true; }
		ImGui::SetItemTooltip("C# で Scene.Exit(\"%s\") と書くと、この線を通ります", exit.name.c_str());
		if (ImGui::BeginCombo("行き先", exit.to.c_str())) {
			for (const GameFlow::Node& node : graph_.nodes) {
				if (node.scene == GameFlow::kAnyScene) { continue; }
				if (ImGui::Selectable(node.scene.c_str(), node.scene == exit.to)) { exit.to = node.scene; changed_ = true; }
			}
			ImGui::EndCombo();
		}

		// --- 暗転と値を戻す ---
		ImGui::SetNextItemWidth(120.0f);
		if (ImGui::InputInt("暗転（フレーム）", &exit.fadeFrames, 0, 0)) {
			exit.fadeFrames = (std::clamp)(exit.fadeFrames, 0, 600);
			changed_ = true;
		}
		ImGui::SetItemTooltip("覆う・明けるそれぞれの長さ（1/60 秒）。0 で暗転しない");
		std::array<float, 3> color = { exit.fadeColor.x, exit.fadeColor.y, exit.fadeColor.z };
		if (ImGui::ColorEdit3("暗転の色", color.data())) {
			exit.fadeColor = { color[0], color[1], color[2] };
			changed_ = true;
		}
		if (ImGui::Checkbox("値を初期値に戻して入る", &exit.resetValues)) { changed_ = true; }
		ImGui::SetItemTooltip("ニューゲーム・タイトルへ戻るなど。下の表の値を全部初期値にしてから、次のシーンに入ります");

		// --- C# の書き方と消す ---
		ImGui::Spacing();
		ImGui::TextDisabled("C#: Scene.Exit(\"%s\");", exit.name.c_str());
		if (ImGui::Button("この出口を消す")) { RemoveExit(index); }
	}

	// ===== シーンをまたぐ値の表 =====
	void GameFlowEditor::DrawValues() {
		ImGui::SeparatorText("シーンをまたぐ値（GameState）");
		ImGui::TextWrapped("宣言すると、再生を始めたときに初期値が入り、C# の書き間違えたキーが問題になります。「今」は今の GameState の値です。");
		static constexpr std::array<const char*, 4> kTypes = { "int", "float", "bool", "string" };

		// --- 表（名前・型・初期値・今・消す） ---
		int removeIndex = -1;
		if (ImGui::BeginTable("##values", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
			// 名前を広く（初期値の2倍）。指定しないと見出しの文字の幅で分けられ、名前が切れる
			ImGui::TableSetupColumn("名前", ImGuiTableColumnFlags_WidthStretch, 2.0f);
			ImGui::TableSetupColumn("型", ImGuiTableColumnFlags_WidthFixed, 64.0f);
			ImGui::TableSetupColumn("初期値", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("今", ImGuiTableColumnFlags_WidthFixed, 56.0f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24.0f);
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < graph_.values.size(); ++i) {
				GameFlow::Value& value = graph_.values[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-1.0f);
				if (InputString("##name", value.name)) { changed_ = true; }
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-1.0f);
				if (ImGui::BeginCombo("##type", value.type.c_str())) {
					for (const char* type : kTypes) {
						if (ImGui::Selectable(type, value.type == type) && value.type != type) {
							value.type = type;
							value.defaultValue = GameFlow::DefaultFor(type);
							changed_ = true;
						}
					}
					ImGui::EndCombo();
				}
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-1.0f);
				if (DrawDefault(value)) { changed_ = true; }
				ImGui::TableNextColumn();
				const json now = GameState::Get(value.name);
				const std::string nowText = now.is_null() ? std::string("-") : now.dump();
				ImGui::TextUnformatted(nowText.c_str());
				ImGui::TableNextColumn();
				if (ImGui::SmallButton("x")) { removeIndex = static_cast<int>(i); }
				ImGui::SetItemTooltip("この値の宣言を消す");
				ImGui::PopID();
			}
			ImGui::EndTable();
		}

		// --- 消す・足す（表を回し終えてから） ---
		if (removeIndex >= 0) {
			graph_.values.erase(graph_.values.begin() + removeIndex);
			changed_ = true;
		}
		if (ImGui::Button("+ 値を足す")) {
			std::string name = "value";
			auto used = [&](const std::string& n) { return std::any_of(graph_.values.begin(), graph_.values.end(), [&](const GameFlow::Value& v) { return v.name == n; }); };
			for (int n = 2; used(name); ++n) { name = "value" + std::to_string(n); }
			graph_.values.push_back({ name, "int", 0 });
			changed_ = true;
		}
	}
#else
	//=============================================================================
	// エディタ（ImGui が無い構成）
	//=============================================================================


	// ===== メニューバー（何もしない） =====
	void GameFlowEditor::DrawMainMenu() {}

	// ===== 窓（何もしない） =====
	void GameFlowEditor::DrawImGui() {}
#endif
}