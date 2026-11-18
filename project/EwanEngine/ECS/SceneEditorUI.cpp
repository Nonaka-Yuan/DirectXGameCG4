#include <optional>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>

#include "SceneEditor.h"
#include "Hierarchy.h"
#include "UI/UIComponents.h"
#include "UI/UISystem.h"
#include "UI/UIStates.h"
#include "Debug/EditorPanels.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

/// エディタの UI パネル（docs/design/ui_editor.md の ②）。UI だけを描いた絵（UIPreview）を出し、
/// 上でクリックして選ぶ・つかんで動かす / 伸ばす・拡大と移動・縦横比と背景の切り替え。
/// 動かす中身は UIEdit（ImGui に依存しない。窓口の ui.drag と同じ関数）。

using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	//=============================================================================
	// UI パネルの見え方と編集の入れ替え
	//=============================================================================


	// ===== 縦横比の候補 =====
	const std::vector<std::pair<std::string, float>>& SceneEditor::UIAspects() {
		static const std::vector<std::pair<std::string, float>> kAspects = {
			{ "ウィンドウ", 0.0f }, { "16:9", 16.0f / 9.0f }, { "16:10", 16.0f / 10.0f }, { "4:3", 4.0f / 3.0f },
			{ "21:9", 21.0f / 9.0f }, { "9:16（縦）", 9.0f / 16.0f },
		};
		return kAspects;
	}

	// ===== 今の縦横比での根の横幅 =====
	float SceneEditor::UIRootWidth() const {
		const auto& aspects = UIAspects();
		const int index = (std::clamp)(uiView_.aspect, 0, static_cast<int>(aspects.size()) - 1);
		const float aspect = aspects[index].second;
		return aspect > 0.0f ? UILayout::kReferenceHeight * aspect : UILayout::RootWidthForScreen();
	}

	// ===== UI の編集の入れ先を入れ替える（録画・状態） =====
	std::unique_ptr<UIEditRedirect> SceneEditor::BeginUIEdit(World& world, Entity& entity) {
		if (!entity.Has<UIRectComponent>()) { return nullptr; }
		// 録画が先（動きを作っている間は、状態の欄より録画）
		if (auto record = uiMotion_.BeginRecord(world, entity)) { return record; }
		if (uiView_.state != "normal") { return std::make_unique<UIStates::EditScope>(entity, uiView_.state); }
		return nullptr;
	}

	// ===== 編集の入れ先の説明 =====
	std::string SceneEditor::UIEditTarget(World& world, const Entity& entity) const {
		if (!entity.Has<UIRectComponent>()) { return {}; }
		if (uiMotion_.CanRecord(world, entity)) {
			return "録画: 動き " + uiMotion_.Name() + " の " + std::format("{:.2f}", uiMotion_.Time()) + " 秒にキーを打っています";
		}
		if (uiView_.state != "normal") { return "「" + uiView_.state + "」の見た目を直しています（UIStates へ）"; }
		return {};
	}

	//=============================================================================
	// 描画（UI パネルの絵）
	//=============================================================================


	// ===== UI だけの絵を描く =====
	bool SceneEditor::RenderUIPreview(World& world, UISystem* ui) {
#ifdef USE_IMGUI
		uiHasSystem_ = ui != nullptr;
		if (!uiWantsPreview_) { return false; }
		uiWantsPreview_ = false;
		if (!uiPreview_) { uiPreview_ = std::make_unique<UIPreview>(); }
		uiPreview_->Render(ui, world, uiParams_);
		return true;
#else
		(void)world; (void)ui;
		return false;
#endif
	}

#ifdef USE_IMGUI
	//=============================================================================
	// 内部の道具（つかむ所）
	//=============================================================================


	namespace {
		constexpr float kHandleSize = 8.0f;                                // つかむ所の四角の大きさ（画素）
		constexpr ImU32 kSelectColor = IM_COL32(255, 210, 60, 255);       // 選んだ四角
		constexpr ImU32 kParentColor = IM_COL32(120, 200, 255, 140);      // 親の四角
		constexpr ImU32 kGuideColor = IM_COL32(255, 80, 200, 230);        // 吸い付いた線
		constexpr ImU32 kCanvasColor = IM_COL32(255, 255, 255, 90);       // 基準の画面の枠

		/// <summary>つかむ所の点（画面の座標）と、その名前</summary>
		struct HandlePoint {
			UIEdit::Handle handle;
			ImVec2 position;
		};

		// ===== 四角の角と辺のつかむ所 =====
		std::vector<HandlePoint> HandlePoints(const ImVec2& a, const ImVec2& b) {
			const float cx = (a.x + b.x) * 0.5f, cy = (a.y + b.y) * 0.5f;
			return {
				{ UIEdit::Handle::TopLeft, a }, { UIEdit::Handle::Top, { cx, a.y } }, { UIEdit::Handle::TopRight, { b.x, a.y } },
				{ UIEdit::Handle::Left, { a.x, cy } }, { UIEdit::Handle::Right, { b.x, cy } },
				{ UIEdit::Handle::BottomLeft, { a.x, b.y } }, { UIEdit::Handle::Bottom, { cx, b.y } }, { UIEdit::Handle::BottomRight, b },
			};
		}

		// ===== つかむ所に合うカーソル =====
		ImGuiMouseCursor CursorFor(UIEdit::Handle handle) {
			switch (handle) {
			case UIEdit::Handle::Left: case UIEdit::Handle::Right: return ImGuiMouseCursor_ResizeEW;
			case UIEdit::Handle::Top: case UIEdit::Handle::Bottom: return ImGuiMouseCursor_ResizeNS;
			case UIEdit::Handle::TopLeft: case UIEdit::Handle::BottomRight: return ImGuiMouseCursor_ResizeNWSE;
			case UIEdit::Handle::TopRight: case UIEdit::Handle::BottomLeft: return ImGuiMouseCursor_ResizeNESW;
			default: return ImGuiMouseCursor_ResizeAll;
			}
		}
	}
#endif

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== UI パネル =====
	void SceneEditor::DrawUIPanel(World& world) {
#ifdef USE_IMGUI
		// --- 開く前の準備・パネルを開く ---
		bool contentVisible = false;
		// 初めて開くとき（imgui.ini に配置が無く、Engine の隣にも重ねられなかったとき）は、真ん中に広めに出す
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos({ viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f }, ImGuiCond_FirstUseEver, { 0.5f, 0.5f });
		ImGui::SetNextWindowSize({ viewport->WorkSize.x * 0.55f, viewport->WorkSize.y * 0.6f }, ImGuiCond_FirstUseEver);
		// 「ゲームの絵」を背景にしている間だけ、ゲームの絵に UI を描かない（下で決め直す）
		UISystem::hideOnScreen = false;
		// 「状態」の欄: normal 以外なら、選んでいる物と子をその状態で描く（パネルを閉じていても、欄の値のまま）
		UIStates::preview = { uiView_.state != "normal", selected_, uiView_.state };
		// タイムラインを前のフレームに出していたら、いったん見せるのをやめる（出すなら下の DrawUITimeline が決め直す）
		if (uiTimelineWasShown_) {
			UIMotions::preview = {};
			uiTimelineWasShown_ = false;
		}
		if (!EditorPanels::Begin("UI", 0, true, &contentVisible)) {
			uiWantsPreview_ = false;
			return;
		}
		if (!contentVisible) {
			uiWantsPreview_ = false;
			ImGui::End();
			return;
		}
		ImGuiIO& io = ImGui::GetIO();

		// --- 帯: 縦横比・拡大・背景・グリッド ---
		const auto& aspects = UIAspects();
		ImGui::SetNextItemWidth(120.0f);
		if (ImGui::BeginCombo("##UIAspect", aspects[(std::clamp)(uiView_.aspect, 0, static_cast<int>(aspects.size()) - 1)].first.c_str())) {
			for (int i = 0; i < static_cast<int>(aspects.size()); ++i) {
				if (ImGui::Selectable(aspects[i].first.c_str(), i == uiView_.aspect)) { uiView_.aspect = i; }
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("画面の縦横比。縦は 1080 のまま、横の幅が変わる（端に付けた物が付いてくるかを確かめる）");
		ImGui::SameLine();
		ImGui::Text("%3.0f%%", uiView_.zoom * 100.0f);
		ImGui::SameLine();
		if (ImGui::SmallButton("全体")) { uiView_.zoom = 1.0f; uiView_.pan = { 0.0f, 0.0f }; }
		ImGui::SetItemTooltip("枠いっぱいに戻す（ホイールで拡大、中ボタンのドラッグで移動）");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(110.0f);
		int background = uiView_.gameBackground ? 1 : 0;
		constexpr std::array<const char*, 2> kBackgrounds = { "単色", "ゲームの絵" };
		if (ImGui::Combo("##UIBackground", &background, kBackgrounds.data(), static_cast<int>(kBackgrounds.size()))) { uiView_.gameBackground = background == 1; }
		ImGui::SetItemTooltip("背景。ゲームの絵は前のフレームの絵で、UI が二重に見えないよう、その間は Game パネルの絵に UI を描かない");
		if (!uiView_.gameBackground) {
			ImGui::SameLine();
			ImGui::ColorEdit4("##UIColor", &uiView_.color.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
		}
		ImGui::SameLine();
		ImGui::Checkbox("グリッド", &uiView_.snapGrid);
		ImGui::SetItemTooltip("動かすと、この間隔に吸い付く（Ctrl を押している間は反対）。外すと、親と兄弟の端・真ん中に吸い付く（Alt で吸い付かない）");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(60.0f);
		ImGui::DragFloat("##UIGrid", &uiView_.grid, 1.0f, 1.0f, 200.0f, "%.0f");
		// 状態: 組み込みの名前と、選んでいる物の UIStates に書いてある名前
		ImGui::SameLine();
		ImGui::TextUnformatted("状態");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(110.0f);
		if (ImGui::BeginCombo("##UIState", uiView_.state.c_str())) {
			std::vector<std::string> names = { "normal" };
			for (const char* name : UIStatesComponent::BuiltinStates()) { names.push_back(name); }
			if (const Entity* chosen = world.Find(selected_)) {
				if (const UIStatesComponent* states = chosen->Get<UIStatesComponent>()) {
					for (const auto& [name, state] : states->states) {
						if (std::find(names.begin(), names.end(), name) == names.end()) { names.push_back(name); }
					}
				}
			}
			for (const std::string& name : names) {
				if (ImGui::Selectable(name.c_str(), name == uiView_.state)) { uiView_.state = name; }
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("選んでいる物と子を、この状態の見た目で描く。normal 以外のとき、パネルで動かした値・Inspector で変えた値は\n保存してある値ではなく UIStates のこの状態へ入る（Normal と違う値だけ）");
		ImGui::SameLine();
		ImGui::Checkbox("タイムライン", &uiView_.timeline);
		ImGui::SetItemTooltip("下に動き（.uimotion.json）のタイムラインを出す。録画を入れると、パネルと Inspector で変えた値が今の時刻のキーになる");
		if (!uiHasSystem_) {
			ImGui::TextColored({ 1.0f, 0.6f, 0.3f, 1.0f }, "このシーンの \"systems\" に UI が無い（UI の部品を付けると入る）");
		}

		// --- 絵の場所: 枠に収まる大きさ × 拡大、真ん中 + 移動（タイムラインを出すなら、下にその分を空ける） ---
		const ImVec2 whole = ImGui::GetContentRegionAvail();
		const float timelineHeight = uiView_.timeline ? (std::clamp)(whole.y * 0.42f, 140.0f, 320.0f) : 0.0f;
		const ImVec2 available = { whole.x, whole.y - timelineHeight };
		if (available.x < 32.0f || available.y < 32.0f) {
			uiWantsPreview_ = false;
			ImGui::End();
			return;
		}
		const float rootWidth = UIRootWidth();
		const float fit = (std::min)(available.x / rootWidth, available.y / UILayout::kReferenceHeight) * 0.92f;
		const float scale = fit * uiView_.zoom;
		const Vector2 origin = {
			std::floor((available.x - rootWidth * scale) * 0.5f + uiView_.pan.x),
			std::floor((available.y - UILayout::kReferenceHeight * scale) * 0.5f + uiView_.pan.y),
		};
		uiParams_.width = static_cast<int>(available.x);
		uiParams_.height = static_cast<int>(available.y);
		uiParams_.origin = origin;
		uiParams_.scale = scale;
		uiParams_.rootWidth = rootWidth;
		uiParams_.background = uiView_.gameBackground ? UIPreview::Background::Game : UIPreview::Background::Color;
		uiParams_.color = uiView_.color;
		uiWantsPreview_ = true;
		UISystem::hideOnScreen = uiView_.gameBackground;

		const ImVec2 imageMin = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##UICanvas", available, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		// 絵は Draw で描く（前のフレームに描いた物を出す。大きさが変わった直後の1フレームだけ、前の大きさのまま）
		if (uiPreview_ && uiPreview_->GetImage().ptr != 0) {
			const ImVec2 imageMax = { imageMin.x + static_cast<float>(uiPreview_->GetWidth()), imageMin.y + static_cast<float>(uiPreview_->GetHeight()) };
			drawList->AddImage(static_cast<ImTextureID>(uiPreview_->GetImage().ptr), imageMin, imageMax);
		}
		drawList->PushClipRect(imageMin, { imageMin.x + available.x, imageMin.y + available.y }, true);

		auto toScreen = [&](const Vector2& p) { return ImVec2{ imageMin.x + origin.x + p.x * scale, imageMin.y + origin.y + p.y * scale }; };
		auto toRef = [&](const ImVec2& s) { return Vector2{ (s.x - imageMin.x - origin.x) / scale, (s.y - imageMin.y - origin.y) / scale }; };
		const Vector2 mouse = toRef(io.MousePos);

		// キャンバスの枠（基準の画面）
		drawList->AddRect(toScreen({ 0.0f, 0.0f }), toScreen({ rootWidth, UILayout::kReferenceHeight }), kCanvasColor);

		// --- 拡大（ホイール。カーソルの下の点はそのまま）と移動（中ボタン） ---
		if (hovered && io.MouseWheel != 0.0f && !uiDragging_) {
			const float newZoom = (std::clamp)(uiView_.zoom * std::pow(1.15f, io.MouseWheel), 0.1f, 16.0f);
			const float ratio = newZoom / uiView_.zoom;
			const Vector2 local = { io.MousePos.x - imageMin.x, io.MousePos.y - imageMin.y };
			const Vector2 newOrigin = { local.x - (local.x - origin.x) * ratio, local.y - (local.y - origin.y) * ratio };
			// 新しい origin になる pan（真ん中に置いた位置との差）
			const float newScale = fit * newZoom;
			uiView_.pan = {
				newOrigin.x - (available.x - rootWidth * newScale) * 0.5f,
				newOrigin.y - (available.y - UILayout::kReferenceHeight * newScale) * 0.5f,
			};
			uiView_.zoom = newZoom;
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { uiPanning_ = true; }
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) { uiPanning_ = false; }
		if (uiPanning_) { uiView_.pan = { uiView_.pan.x + io.MouseDelta.x, uiView_.pan.y + io.MouseDelta.y }; }

		// --- 状態を直している間の入れ替え ---
		// 状態を直している間: 選んでいる物の部品に、その状態の値を入れておく（いつもの操作が、その状態の値を動かす）。
		// 下の End で、変わった値を UIStates へ写して元に戻す。履歴の写しは、入れ替える前に取る
		Entity* stateEntity = world.Find(selected_);
		if (stateEntity && !stateEntity->Has<UIRectComponent>()) { stateEntity = nullptr; }
		std::vector<EditorHistory::Snapshot> stateBefore;
		std::unique_ptr<UIEditRedirect> stateScope;
		const std::string redirectLabel = stateEntity ? UIEditTarget(world, *stateEntity) : std::string();
		if (stateEntity) {
			stateBefore = { EditorHistory::Capture(*stateEntity) };
			stateScope = BeginUIEdit(world, *stateEntity);
			if (!stateScope) { stateEntity = nullptr; }
		}
		bool recordMove = false;
		std::string moveLabel;

		// --- 選んでいる UI の四角 ---
		Entity* selected = world.Find(selected_);
		UILayout::Rect selectedRect, parentRect;
		const bool hasSelection = selected && selected->Has<UIRectComponent>() && UILayout::Find(world, *selected, rootWidth, selectedRect, &parentRect);

		// カーソルの下のつかむ所（角・辺 → 四角の中）
		bool overHandle = false;
		UIEdit::Handle hoverHandle = UIEdit::Handle::Move;
		if (hasSelection && hovered && !uiDragging_) {
			const ImVec2 a = toScreen(selectedRect.min);
			const ImVec2 b = toScreen({ selectedRect.min.x + selectedRect.size.x, selectedRect.min.y + selectedRect.size.y });
			for (const HandlePoint& h : HandlePoints(a, b)) {
				if (std::abs(io.MousePos.x - h.position.x) <= kHandleSize && std::abs(io.MousePos.y - h.position.y) <= kHandleSize) {
					overHandle = true;
					hoverHandle = h.handle;
					break;
				}
			}
			if (!overHandle && io.MousePos.x >= a.x && io.MousePos.x <= b.x && io.MousePos.y >= a.y && io.MousePos.y <= b.y) {
				overHandle = true;
				hoverHandle = UIEdit::Handle::Move;
			}
			if (overHandle) { ImGui::SetMouseCursor(CursorFor(hoverHandle)); }
		}

		// --- 左クリック: つかむ所なら動かし始める。そうでなければ選ぶ（同じ点をもう一度で奥の物）して、そのまま動かせる ---
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			Entity* target = nullptr;
			UIEdit::Handle handle = hoverHandle;
			UILayout::Rect startRect = selectedRect;
			// 角と辺はいつも、選んでいる物。四角の中は、同じ点をもう一度クリックしたら奥の物へ
			const bool samePoint = std::abs(mouse.x - uiLastClick_.x) * scale < 3.0f && std::abs(mouse.y - uiLastClick_.y) * scale < 3.0f;
			if (overHandle && (handle != UIEdit::Handle::Move || !samePoint)) {
				target = selected;
			} else {
				target = UIEdit::Pick(world, mouse, rootWidth, samePoint ? selected_ : kInvalidEntity);
				handle = UIEdit::Handle::Move;
				selected_ = target ? target->GetId() : kInvalidEntity;
				if (target) { UILayout::Find(world, *target, rootWidth, startRect); }
			}
			uiLastClick_ = mouse;
			if (target) {
				uiDragging_ = true;
				uiDragMoved_ = false;
				uiHandle_ = handle;
				uiStart_ = startRect;
				uiStartMouse_ = mouse;
				uiDragEntity_ = target->GetId();
				// 状態を直している物は、入れ替える前の写し（入れ替えた値を「前」にしない）
				uiBefore_ = (stateScope && target == stateEntity) ? stateBefore : std::vector{ EditorHistory::Capture(*target) };
			}
		}

		// --- つかんでいる間 ---
		if (uiDragging_) {
			Entity* target = world.Find(uiDragEntity_);
			if (!target) {
				uiDragging_ = false;
			} else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				const Vector2 delta = { mouse.x - uiStartMouse_.x, mouse.y - uiStartMouse_.y };
				// 少し動かすまでは、クリックだけ（選ぶだけ）として扱う
				if (uiDragMoved_ || std::abs(delta.x) * scale > 2.0f || std::abs(delta.y) * scale > 2.0f) {
					uiDragMoved_ = true;
					UIEdit::DragOptions options;
					const bool grid = uiView_.snapGrid != io.KeyCtrl;
					options.grid = grid ? uiView_.grid : 0.0f;
					options.guides = !grid && !io.KeyAlt;
					options.threshold = 6.0f / scale;
					options.keepAspect = io.KeyShift;
					uiGuides_ = UIEdit::Drag(world, *target, uiStart_, uiHandle_, delta, options, rootWidth);
				}
				ImGui::SetMouseCursor(CursorFor(uiHandle_));
			} else {
				// はなした: 動かしていれば、つかむ前の写しと比べて履歴に残す（Ctrl+Z で戻せる）
				// 履歴に残すのは、状態の入れ替えを戻した後（下）
				if (uiDragMoved_) {
					recordMove = true;
					moveLabel = (stateScope ? "Edit " + redirectLabel + " of " : "Move UI ") + target->GetName();
				} else {
					uiBefore_.clear();
				}
				uiDragging_ = false;
				uiGuides_.clear();
			}
		}

		// --- 重ねて描く: 親の四角・選んだ四角・つかむ所・アンカーの印・吸い付いた線 ---
		if (selected && selected->Has<UIRectComponent>() && UILayout::Find(world, *selected, rootWidth, selectedRect, &parentRect)) {
			const ImVec2 pa = toScreen(parentRect.min);
			const ImVec2 pb = toScreen({ parentRect.min.x + parentRect.size.x, parentRect.min.y + parentRect.size.y });
			drawList->AddRect(pa, pb, kParentColor, 0.0f, 0, 1.0f);
			const ImVec2 a = toScreen(selectedRect.min);
			const ImVec2 b = toScreen({ selectedRect.min.x + selectedRect.size.x, selectedRect.min.y + selectedRect.size.y });
			drawList->AddRect(a, b, kSelectColor, 0.0f, 0, 2.0f);
			for (const HandlePoint& h : HandlePoints(a, b)) {
				const float s = kHandleSize * 0.5f;
				drawList->AddRectFilled({ h.position.x - s, h.position.y - s }, { h.position.x + s, h.position.y + s }, IM_COL32(30, 30, 30, 255));
				drawList->AddRect({ h.position.x - s, h.position.y - s }, { h.position.x + s, h.position.y + s }, kSelectColor);
			}
			// アンカー: 親の四角の中の anchorMin と anchorMax の点（同じなら1つ）に、小さな三角
			const UIRectComponent& rect = *selected->Get<UIRectComponent>();
			auto anchorPoint = [&](const Vector2& t) { return toScreen({ parentRect.min.x + parentRect.size.x * t.x, parentRect.min.y + parentRect.size.y * t.y }); };
			const std::array<Vector2, 4> corners = { { rect.anchorMin, { rect.anchorMax.x, rect.anchorMin.y }, { rect.anchorMin.x, rect.anchorMax.y }, rect.anchorMax } };
			for (const Vector2& c : corners) {
				const ImVec2 p = anchorPoint(c);
				drawList->AddTriangleFilled({ p.x, p.y - 7.0f }, { p.x - 5.0f, p.y + 3.0f }, { p.x + 5.0f, p.y + 3.0f }, IM_COL32(255, 255, 255, 220));
			}
			// 基準点（pivot）
			const ImVec2 pivot = toScreen({ selectedRect.min.x + selectedRect.size.x * rect.pivot.x, selectedRect.min.y + selectedRect.size.y * rect.pivot.y });
			drawList->AddCircle(pivot, 5.0f, IM_COL32(80, 160, 255, 255), 12, 2.0f);
		}
		for (const UIEdit::Guide& g : uiGuides_) {
			if (g.vertical) {
				drawList->AddLine(toScreen({ g.position, g.from }), toScreen({ g.position, g.to }), kGuideColor, 1.5f);
			} else {
				drawList->AddLine(toScreen({ g.from, g.position }), toScreen({ g.to, g.position }), kGuideColor, 1.5f);
			}
		}
		// 状態を直している間は、どの状態を直しているかを縁の色と文字で出す（保存してある値と取り違えないように）
		if (stateEntity) {
			const ImU32 stateColor = IM_COL32(255, 170, 60, 255);
			drawList->AddRect(imageMin, { imageMin.x + available.x, imageMin.y + available.y }, stateColor, 0.0f, 0, 3.0f);
			std::array<char, 160> banner = {};
			snprintf(banner.data(), banner.size(), "%s: %s", stateEntity->GetName().c_str(), redirectLabel.c_str());
			drawList->AddText({ imageMin.x + 8.0f, imageMin.y + 6.0f }, stateColor, banner.data());
		}
		drawList->PopClipRect();
		if (stateScope) { stateScope->End(); }
		if (recordMove) {
			history_.RecordModify(moveLabel, std::move(uiBefore_), world);
			uiBefore_.clear();
		}

		// --- 下の端に、今の四角の値 ---
		if (hasSelection) {
			std::array<char, 160> text = {};
			snprintf(text.data(), text.size(), "%s  x %.0f  y %.0f  w %.0f  h %.0f", selected->GetName().c_str(), selectedRect.min.x, selectedRect.min.y, selectedRect.size.x, selectedRect.size.y);
			drawList->AddText({ imageMin.x + 8.0f, imageMin.y + available.y - 22.0f }, IM_COL32(255, 255, 255, 200), text.data());
		} else {
			drawList->AddText({ imageMin.x + 8.0f, imageMin.y + available.y - 22.0f }, IM_COL32(255, 255, 255, 140),
				"クリックで選ぶ（もう一度で奥の物）・つかんで動かす・角と辺で伸ばす（Shift で縦横比）・ホイールで拡大・中ボタンで移動");
		}
		if (uiView_.timeline) { DrawUITimeline(world, timelineHeight - ImGui::GetStyle().ItemSpacing.y); }
		ImGui::End();
#else
		(void)world;
#endif
	}

	// ===== UI パネルの下のタイムライン =====
	void SceneEditor::DrawUITimeline(World& world, float height) {
#ifdef USE_IMGUI
		ImGuiIO& io = ImGui::GetIO();
		ImGui::BeginChild("##UITimeline", { 0.0f, height }, ImGuiChildFlags_Borders);
		uiTimelineWasShown_ = true;
		Entity* selectedEntity = world.Find(selected_);
		const bool selectedIsUI = selectedEntity && selectedEntity->Has<UIRectComponent>();

		// --- 1 段目: 動きを開く・作る・対象 ---
		const std::vector<std::string> names = UIMotionLibrary::List();
		ImGui::SetNextItemWidth(170.0f);
		if (ImGui::BeginCombo("##UIMotionOpen", uiMotion_.IsOpen() ? uiMotion_.Name().c_str() : "（動きを開く）")) {
			for (const std::string& name : names) {
				if (ImGui::Selectable(name.c_str(), name == uiMotion_.Name())) {
					uiMotion_.Open(name, selectedIsUI ? selected_ : uiMotion_.Root());
					uiKeyTrack_ = uiKey_ = -1;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("resources/ui/motions/ の .uimotion.json。開くと、選んでいる UI を対象（流す物）にして見せる");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(150.0f);
		ImGui::InputTextWithHint("##UIMotionNew", "新しい動きの名前", uiNewMotion_.data(), uiNewMotion_.size());
		ImGui::SameLine();
		const std::string newName = uiNewMotion_.data();
		const bool validName = !newName.empty() && std::all_of(newName.begin(), newName.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-'; });
		const bool exists = std::find(names.begin(), names.end(), newName) != names.end();
		ImGui::BeginDisabled(!validName || exists);
		if (ImGui::Button("作る")) {
			uiMotion_.Open(newName, selectedIsUI ? selected_ : kInvalidEntity);
			uiNewMotion_[0] = '\0';
			uiKeyTrack_ = uiKey_ = -1;
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip(exists ? "同じ名前の動きがある" : "英数字・_・- の名前。保存するまでファイルはできない");
		if (!uiMotion_.IsOpen()) {
			ImGui::TextDisabled("動きを開くか作る。対象（流す物）は、そのとき選んでいる UI。録画を入れて、パネルで動かす・Inspector で値を変えると、今の時刻にキーが入る");
			ImGui::EndChild();
			return;
		}
		uiMotion_.Tick(io.DeltaTime);
		uiMotion_.ApplyPreview();
		std::shared_ptr<UIMotionAsset> asset = uiMotion_.Asset();

		ImGui::SameLine();
		const Entity* root = world.Find(uiMotion_.Root());
		ImGui::Text("対象: %s", root ? root->GetName().c_str() : "（無し）");
		ImGui::SameLine();
		ImGui::BeginDisabled(!selectedIsUI || selected_ == uiMotion_.Root());
		if (ImGui::SmallButton("選んでいる物にする")) { uiMotion_.SetRoot(selected_); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("動きを見せる・録画する基準の UI（C# の PlayUIMotion を呼ぶ物）。トラックの対象は、ここから見た子の名前");
		ImGui::SameLine(0.0f, 24.0f);
		if (ImGui::RadioButton("キー", !uiView_.curve)) { uiView_.curve = false; }
		ImGui::SetItemTooltip("行ごとにキーを菱形で並べる（時刻を合わせる）");
		ImGui::SameLine();
		if (ImGui::RadioButton("カーブ", uiView_.curve)) { uiView_.curve = true; }
		ImGui::SetItemTooltip("選んだ行の値を時間のグラフで（緩急の形が見える。点をつかんで時刻と値を動かす）");

		// --- 2 段目: 再生・録画・時刻・長さ・保存 ---
		// ▶ / ‖ は同じボタン（## の後ろが同じなので、絵が替わっても同じ物として扱われる）。■ は止めて頭へ（Game ビューの停止と同じ）
		const bool playing = uiMotion_.IsPlaying();
		if (ImGui::Button(playing ? "‖##UIMotionPlay" : "▶##UIMotionPlay", { 28.0f, 0.0f })) {
			if (!playing && uiMotion_.Time() >= asset->lengthSeconds) { uiMotion_.SetTime(0.0f); }
			uiMotion_.SetPlaying(!playing);
		}
		ImGui::SetItemTooltip(playing ? "一時停止（今の時刻のまま）" : "流して見る（本当の時間。終わりにいれば頭から）");
		ImGui::SameLine();
		if (ImGui::Button("■##UIMotionStop", { 28.0f, 0.0f })) { uiMotion_.Stop(); }
		ImGui::SetItemTooltip("止めて頭（0 秒）に戻す");
		ImGui::SameLine();
		const bool recording = uiMotion_.IsRecording();
		if (recording) { ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.15f, 0.15f, 1.0f)); }
		if (ImGui::Button("● 録画")) { uiMotion_.SetRecording(!recording); }
		if (recording) { ImGui::PopStyleColor(); }
		ImGui::SetItemTooltip("入れている間、対象とその子をパネルで動かす・Inspector で値を変えると、今の時刻のキーになる（保存してある値は変わらない）");
		ImGui::SameLine();
		float time = uiMotion_.Time();
		ImGui::SetNextItemWidth(80.0f);
		if (ImGui::DragFloat("秒##UIMotionTime", &time, 0.005f, 0.0f, asset->lengthSeconds, "%.3f")) { uiMotion_.SetTime(time); uiMotion_.SetPlaying(false); }
		ImGui::SameLine();
		float length = asset->lengthSeconds;
		ImGui::SetNextItemWidth(80.0f);
		if (ImGui::DragFloat("長さ##UIMotionLength", &length, 0.01f, 0.0f, 30.0f, "%.2f")) { uiMotion_.SetLength(length); }
		ImGui::SameLine();
		bool loop = asset->loop, hold = asset->hold, gameTime = asset->gameTime;
		if (ImGui::Checkbox("繰り返す", &loop)) { uiMotion_.SetLoop(loop); }
		ImGui::SameLine();
		if (ImGui::Checkbox("残す", &hold)) { uiMotion_.SetHold(hold); }
		ImGui::SetItemTooltip("流し終えても最後の値のまま残す（hold）");
		ImGui::SameLine();
		if (ImGui::Checkbox("ゲームの時間", &gameTime)) { uiMotion_.SetGameTime(gameTime); }
		ImGui::SetItemTooltip("スロー・ヒットストップ・一時停止に従う（外すと本当の時間。一時停止のメニューも動く）");
		ImGui::SameLine();
		ImGui::BeginDisabled(!uiMotion_.CanUndo());
		if (ImGui::SmallButton("元に戻す##UIMotion")) { uiMotion_.Undo(); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!uiMotion_.CanRedo());
		if (ImGui::SmallButton("やり直す##UIMotion")) { uiMotion_.Redo(); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button(uiMotion_.IsDirty() ? "保存 *##UIMotion" : "保存##UIMotion")) {
			uiMotionError_.clear();
			uiMotion_.Save(&uiMotionError_);
		}
		ImGui::SetItemTooltip("%s へ書く（流れている同じ動きも変わる）", UIMotionLibrary::PathOf(uiMotion_.Name()).c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton("閉じる##UIMotion")) {
			uiMotion_.Close();
			ImGui::EndChild();
			return;
		}
		if (!uiMotionError_.empty()) { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", uiMotionError_.c_str()); }

		// --- 時間軸: 左に行の名前、右にルーラーとキー（カーブの表示なら、右は値のグラフ）。いちばん下に選んだキーの欄 ---
		constexpr float kLabelWidth = 230.0f, kRowHeight = 22.0f, kRulerHeight = 22.0f, kKeyRowHeight = 40.0f;
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 area = ImGui::GetContentRegionAvail();
		const float trackWidth = (std::max)(80.0f, area.x - kLabelWidth);
		const float shownLength = (std::max)(asset->lengthSeconds, 0.1f) * 1.05f;
		const float pxPerSecond = (trackWidth - 16.0f) / shownLength;
		const float trackLeft = origin.x + kLabelWidth + 8.0f;
		auto xOf = [&](float seconds) { return trackLeft + seconds * pxPerSecond; };
		auto secondsAt = [&](float x) {
			// 1 フレーム（1/60 秒）に吸い付く
			const float s = (std::max)(0.0f, (x - trackLeft) / pxPerSecond);
			return std::round(s * 60.0f) / 60.0f;
		};
		auto componentCount = [](UIChannel::Id channel) {
			switch (UIChannel::Get(channel).kind) {
			case UIChannel::Kind::Float: return 1;
			case UIChannel::Kind::Vector2: return 2;
			case UIChannel::Kind::Color: return 4;
			default: return 0;
			}
		};
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ImU32 kRulerBg = IM_COL32(40, 42, 48, 255), kTick = IM_COL32(150, 150, 160, 255), kKey = IM_COL32(230, 200, 90, 255),
			kKeySelected = IM_COL32(255, 120, 60, 255), kPlayhead = IM_COL32(255, 70, 70, 255);
		const int trackCount = static_cast<int>(asset->tracks.size());
		// 選んでいたトラック・キーが無くなっていたら外す（元に戻す・消すの後）
		if (uiKeyTrack_ >= trackCount) { uiKeyTrack_ = uiKey_ = -1; }
		if (uiKeyTrack_ >= 0 && uiKey_ >= static_cast<int>(asset->tracks[uiKeyTrack_].keys.size())) { uiKey_ = -1; }
		const bool curveMode = uiView_.curve;
		const float rowsBottom = origin.y + kRulerHeight + (std::max)(1, trackCount) * kRowHeight;
		const float graphBottom = (std::max)(origin.y + kRulerHeight + 90.0f, origin.y + area.y - kKeyRowHeight);
		const float bottom = curveMode ? graphBottom : rowsBottom;

		// --- ルーラー（クリック・ドラッグで時刻） ---
		drawList->AddRectFilled({ origin.x + kLabelWidth, origin.y }, { origin.x + kLabelWidth + trackWidth, origin.y + kRulerHeight }, kRulerBg);
		const float step = pxPerSecond * 0.1f >= 10.0f ? 0.1f : (pxPerSecond * 0.5f >= 10.0f ? 0.5f : 1.0f);
		for (int i = 0; i * step <= shownLength; ++i) {
			const float s = i * step;
			const float x = xOf(s);
			const bool major = i % 5 == 0;
			drawList->AddLine({ x, origin.y + (major ? 4.0f : 12.0f) }, { x, origin.y + kRulerHeight }, kTick);
			// 間が広ければ、全部の目盛りに数を書く
			if (major || pxPerSecond * step >= 36.0f) {
				std::array<char, 16> label = {};
				snprintf(label.data(), label.size(), "%.1f", s);
				drawList->AddText({ x + 2.0f, origin.y + 2.0f }, kTick, label.data());
			}
		}
		ImGui::SetCursorScreenPos({ origin.x + kLabelWidth, origin.y });
		ImGui::InvisibleButton("##UIMotionRuler", { trackWidth, kRulerHeight });
		// 押している間はずっと、カーソルの時刻へ（流している途中でも止めて合わせる）
		if (ImGui::IsItemActive()) {
			uiMotion_.SetPlaying(false);
			uiMotion_.SetTime(secondsAt(io.MousePos.x));
		}
		ImGui::SetItemTooltip("クリック・ドラッグで時刻を合わせる");

		// --- 行（左の名前。キーの表示なら右に菱形） ---
		bool changed = false;
		for (int t = 0; t < trackCount && !changed; ++t) {
			const UIMotionAsset::Track& track = asset->tracks[t];
			const float y = origin.y + kRulerHeight + t * kRowHeight;
			if (t % 2 == 0) { drawList->AddRectFilled({ origin.x, y }, { origin.x + (curveMode ? kLabelWidth : kLabelWidth + trackWidth), y + kRowHeight }, IM_COL32(255, 255, 255, 10)); }
			if (t == uiKeyTrack_) { drawList->AddRectFilled({ origin.x, y }, { origin.x + kLabelWidth, y + kRowHeight }, IM_COL32(80, 120, 200, 90)); }
			const UIChannel::Info& info = UIChannel::Get(track.channel);
			std::array<char, 160> label = {};
			snprintf(label.data(), label.size(), "%s%s%s（%s）", track.target.c_str(), track.target.empty() ? "" : " / ", info.label, UIMotionAsset::ModeName(track.mode));
			drawList->AddText({ origin.x + 6.0f, y + 3.0f }, IM_COL32(220, 220, 220, 255), label.data());
			ImGui::PushID(t);
			ImGui::SetCursorScreenPos({ origin.x, y });
			ImGui::InvisibleButton("##trackLabel", { kLabelWidth, kRowHeight });
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && uiKeyTrack_ != t) {
				uiKeyTrack_ = t;
				uiKey_ = -1;
				uiCurveComponent_ = 0;
			}
			ImGui::SetItemTooltip("%s。クリックで選ぶ（カーブに出す）・右クリックで消す", info.name);
			if (ImGui::BeginPopupContextItem("##trackMenu")) {
				if (ImGui::MenuItem("このトラックを消す")) {
					uiMotion_.RemoveTrack(t);
					uiKeyTrack_ = uiKey_ = -1;
					changed = true;
				}
				ImGui::EndPopup();
			}
			// キー（菱形）: クリックで選ぶ・ドラッグで時刻・右クリックで緩急
			for (int k = 0; !curveMode && k < static_cast<int>(track.keys.size()) && !changed; ++k) {
				const UIMotionAsset::Key& key = track.keys[k];
				const float x = xOf(key.seconds), cy = y + kRowHeight * 0.5f;
				const bool isSelected = t == uiKeyTrack_ && k == uiKey_;
				const float r = 6.0f;
				drawList->AddQuadFilled({ x, cy - r }, { x + r, cy }, { x, cy + r }, { x - r, cy }, isSelected ? kKeySelected : kKey);
				ImGui::PushID(k);
				ImGui::SetCursorScreenPos({ x - r, cy - r });
				ImGui::InvisibleButton("##key", { r * 2.0f, r * 2.0f });
				if (ImGui::IsItemActivated()) {
					uiKeyTrack_ = t;
					uiKey_ = k;
					uiKeyDragging_ = true;
				}
				if (ImGui::IsItemActive() && uiKeyDragging_ && std::abs(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x) > 2.0f) {
					const float wanted = secondsAt(io.MousePos.x);
					if (std::abs(wanted - key.seconds) > 1e-4f) {
						uiKey_ = uiMotion_.MoveKey(t, k, wanted);
						changed = true;
					}
				}
				if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { uiKeyDragging_ = false; }
				if (!changed && ImGui::IsItemHovered()) {
					ImGui::SetTooltip("%.3f 秒（%.0f フレーム）\n値 %s\n緩急 %s", key.seconds, key.seconds * 60.0f,
						UIMotionAsset::ToJson(track.channel, key.value).dump().c_str(), key.ease.c_str());
				}
				if (!changed && ImGui::BeginPopupContextItem("##keyMenu")) {
					ImGui::TextDisabled("次のキーまでの緩急");
					for (const char* ease : UIEase::Names()) {
						if (ImGui::MenuItem(ease, nullptr, key.ease == ease)) { uiMotion_.SetEase(t, k, ease); changed = true; }
					}
					ImGui::Separator();
					if (ImGui::MenuItem("このキーを消す")) {
						uiMotion_.RemoveKey(t, k);
						uiKeyTrack_ = uiKey_ = -1;
						changed = true;
					}
					ImGui::EndPopup();
				}
				ImGui::PopID();
			}
			ImGui::PopID();
		}
		if (trackCount == 0) {
			drawList->AddText({ origin.x + 6.0f, origin.y + kRulerHeight + 3.0f }, IM_COL32(160, 160, 160, 255),
				"キーが無い。● 録画を入れて、時刻を決めてから、パネルで動かす・Inspector で値を変える");
		}

		// --- カーブ: 選んだトラックの値を時間のグラフに（緩急の形がそのまま見える）。点をつかんで時刻と値を動かす ---
		if (curveMode && !changed) {
			const float gx0 = origin.x + kLabelWidth, gx1 = gx0 + trackWidth;
			const float gy0 = origin.y + kRulerHeight, gy1 = graphBottom;
			drawList->AddRectFilled({ gx0, gy0 }, { gx1, gy1 }, IM_COL32(28, 28, 32, 255));
			const UIMotionAsset::Track* track = uiKeyTrack_ >= 0 ? &asset->tracks[uiKeyTrack_] : nullptr;
			const int count = track ? componentCount(track->channel) : 0;
			if (!track) {
				drawList->AddText({ gx0 + 8.0f, gy0 + 8.0f }, IM_COL32(160, 160, 160, 255), "左の行をクリックすると、その値のカーブが出る");
			} else if (count == 0) {
				drawList->AddText({ gx0 + 8.0f, gy0 + 8.0f }, IM_COL32(160, 160, 160, 255), "数でない値（文字・絵・表示）はカーブにならない。キーの表示か、下の欄で直す");
			} else {
				uiCurveComponent_ = (std::clamp)(uiCurveComponent_, 0, count - 1);
				const int edit = uiCurveComponent_;
				// 動かす成分（左の行の下）
				static constexpr std::array<const char*, 2> kVectorNames = { "X", "Y" };
				static constexpr std::array<const char*, 4> kColorNames = { "R", "G", "B", "A" };
				ImGui::SetCursorScreenPos({ origin.x + 6.0f, (std::min)(rowsBottom + 6.0f, gy1 - 26.0f) });
				for (int c = 0; c < count && count > 1; ++c) {
					if (c > 0) { ImGui::SameLine(); }
					if (ImGui::RadioButton(count == 2 ? kVectorNames[c] : kColorNames[c], edit == c)) { uiCurveComponent_ = c; }
				}
				if (count > 1) { ImGui::SetItemTooltip("つかんで動かす成分（ほかの成分も薄く描く）"); }

				// 縦の範囲: カーブの最小〜最大（つかんでいる間は始めたときのまま。動かすたびに目盛りが変わらないように）
				float lo = 0.0f, hi = 1.0f;
				if (uiCurveDrag_) {
					lo = uiCurveLo_;
					hi = uiCurveHi_;
				} else {
					bool first = true;
					auto include = [&](float v) {
						lo = first ? v : (std::min)(lo, v);
						hi = first ? v : (std::max)(hi, v);
						first = false;
					};
					for (int i = 0; i <= 64; ++i) {
						const UIMotionAsset::Value v = UIMotionAsset::Evaluate(*track, shownLength * static_cast<float>(i) / 64.0f);
						for (int c = 0; c < count; ++c) { include(v.v[c]); }
					}
					for (const UIMotionAsset::Key& k : track->keys) {
						for (int c = 0; c < count; ++c) { include(k.value.v[c]); }
					}
					if (hi - lo < 1e-3f) { lo -= 0.5f; hi += 0.5f; }
					const float pad = (hi - lo) * 0.12f;
					lo -= pad;
					hi += pad;
				}
				const float inner = gy1 - gy0 - 12.0f;
				auto yOf = [&](float v) { return gy1 - 6.0f - (v - lo) / (hi - lo) * inner; };
				auto valueAt = [&](float y) { return lo + (gy1 - 6.0f - y) / inner * (hi - lo); };

				// 目盛り（横線 4 本と数）・0 の線
				for (int i = 0; i <= 4; ++i) {
					const float v = lo + (hi - lo) * static_cast<float>(i) / 4.0f;
					const float y = yOf(v);
					drawList->AddLine({ gx0, y }, { gx1, y }, IM_COL32(55, 55, 62, 255));
					std::array<char, 32> text = {};
					snprintf(text.data(), text.size(), "%.2f", v);
					drawList->AddText({ gx0 + 3.0f, y - 14.0f }, IM_COL32(130, 130, 140, 255), text.data());
				}
				if (lo < 0.0f && hi > 0.0f) { drawList->AddLine({ gx0, yOf(0.0f) }, { gx1, yOf(0.0f) }, IM_COL32(95, 95, 105, 255)); }

				// 線: 緩急を入れた本当の値を 2 画素ごとに。X/R 赤・Y/G 緑・B 青・A 白、動かす成分を濃く
				const std::array<ImU32, 4> kColors = { IM_COL32(235, 95, 95, 255), IM_COL32(110, 215, 110, 255), IM_COL32(100, 150, 245, 255), IM_COL32(230, 230, 230, 255) };
				for (int c = 0; c < count; ++c) {
					const ImU32 color = count == 1 ? IM_COL32(235, 235, 235, 255) : (c == edit ? kColors[c] : (kColors[c] & 0x00FFFFFF) | 0x60000000);
					std::vector<ImVec2> points;
					for (float x = trackLeft; x <= gx1; x += 2.0f) {
						const float s = (x - trackLeft) / pxPerSecond;
						points.push_back({ x, yOf(UIMotionAsset::Evaluate(*track, s).v[c]) });
					}
					if (points.size() >= 2) { drawList->AddPolyline(points.data(), static_cast<int>(points.size()), color, 0, c == edit ? 2.0f : 1.5f); }
				}
				// 点（動かす成分）
				for (int k = 0; k < static_cast<int>(track->keys.size()); ++k) {
					const ImVec2 p = { xOf(track->keys[k].seconds), yOf(track->keys[k].value.v[edit]) };
					const bool isSelected = k == uiKey_;
					drawList->AddCircleFilled(p, isSelected ? 6.0f : 4.5f, isSelected ? kKeySelected : kKey);
				}

				// つかむ・足す・右クリック
				ImGui::SetCursorScreenPos({ gx0, gy0 });
				ImGui::InvisibleButton("##UIMotionCurve", { trackWidth, gy1 - gy0 }, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
				const ImVec2 mouse = io.MousePos;
				auto nearest = [&]() {
					int best = -1;
					float bestDistance = 9.0f * 9.0f;
					for (int k = 0; k < static_cast<int>(track->keys.size()); ++k) {
						const float dx = xOf(track->keys[k].seconds) - mouse.x, dy = yOf(track->keys[k].value.v[edit]) - mouse.y;
						if (dx * dx + dy * dy < bestDistance) { bestDistance = dx * dx + dy * dy; best = k; }
					}
					return best;
				};
				if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
					if (const int hit = nearest(); hit >= 0) {
						uiKey_ = hit;
						uiCurveDrag_ = true;
						uiCurveLo_ = lo;
						uiCurveHi_ = hi;
					}
				}
				if (uiCurveDrag_ && uiKey_ >= 0 && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
					const ImVec2 delta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
					if (std::abs(delta.x) + std::abs(delta.y) > 1.0f) {
						UIMotionAsset::Value value = track->keys[uiKey_].value;
						value.v[edit] = valueAt(mouse.y);
						uiKey_ = uiMotion_.DragKey(uiKeyTrack_, uiKey_, secondsAt(mouse.x), value);
						changed = true;
					}
				}
				if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { uiCurveDrag_ = false; }
				if (!changed && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && nearest() < 0) {
					// 足す: その時刻の今の値で（形を変えない）、動かす成分だけカーソルの高さに
					const int added = uiMotion_.AddKey(uiKeyTrack_, secondsAt(mouse.x));
					if (added >= 0) {
						UIMotionAsset::Value value = asset->tracks[uiKeyTrack_].keys[added].value;
						value.v[edit] = valueAt(mouse.y);
						uiMotion_.SetKeyValue(uiKeyTrack_, added, value);
						uiKey_ = added;
					}
					changed = true;
				}
				if (!changed && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
					if (const int hit = nearest(); hit >= 0) {
						uiKey_ = hit;
						ImGui::OpenPopup("##UIMotionCurveKey");
					}
				}
				if (!changed && ImGui::IsItemHovered() && !uiCurveDrag_) {
					ImGui::SetTooltip("点をつかんで時刻と値を動かす / 何も無い所をダブルクリックで足す / 点を右クリックで緩急・消す");
				}
			}
		}
		if (ImGui::BeginPopup("##UIMotionCurveKey")) {
			if (uiKeyTrack_ >= 0 && uiKey_ >= 0 && uiKeyTrack_ < static_cast<int>(asset->tracks.size()) && uiKey_ < static_cast<int>(asset->tracks[uiKeyTrack_].keys.size())) {
				const std::string current = asset->tracks[uiKeyTrack_].keys[uiKey_].ease;
				ImGui::TextDisabled("次のキーまでの緩急");
				for (const char* ease : UIEase::Names()) {
					if (ImGui::MenuItem(ease, nullptr, current == ease)) { uiMotion_.SetEase(uiKeyTrack_, uiKey_, ease); }
				}
				ImGui::Separator();
				if (ImGui::MenuItem("このキーを消す")) {
					uiMotion_.RemoveKey(uiKeyTrack_, uiKey_);
					uiKey_ = -1;
				}
			}
			ImGui::EndPopup();
		}

		// --- 長さの終わりと今の時刻・Delete で消す ---
		drawList->AddLine({ xOf(asset->lengthSeconds), origin.y }, { xOf(asset->lengthSeconds), bottom }, IM_COL32(120, 160, 255, 160), 1.0f);
		drawList->AddLine({ xOf(uiMotion_.Time()), origin.y }, { xOf(uiMotion_.Time()), bottom }, kPlayhead, 2.0f);
		// 選んでいるキーを Delete で消す（タイムラインに触っているときだけ）
		if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Delete) && uiKeyTrack_ >= 0 && uiKey_ >= 0) {
			uiMotion_.RemoveKey(uiKeyTrack_, uiKey_);
			uiKey_ = -1;
			changed = true;
		}

		// --- 選んだキーを数で（時刻・値・緩急）。数でない値（文字・絵）もここで直す ---
		ImGui::SetCursorScreenPos({ origin.x + 4.0f, bottom + 4.0f });
		const bool keyValid = !changed && uiKeyTrack_ >= 0 && uiKey_ >= 0 && uiKeyTrack_ < static_cast<int>(asset->tracks.size())
			&& uiKey_ < static_cast<int>(asset->tracks[uiKeyTrack_].keys.size());
		if (keyValid) {
			const UIMotionAsset::Track& track = asset->tracks[uiKeyTrack_];
			UIMotionAsset::Key key = track.keys[uiKey_];
			const UIChannel::Info& info = UIChannel::Get(track.channel);
			ImGui::AlignTextToFramePadding();
			ImGui::Text("キー: %s", info.label);
			ImGui::SameLine();
			float seconds = key.seconds;
			ImGui::SetNextItemWidth(80.0f);
			bool done = false;
			if (ImGui::DragFloat("秒##UIMotionKey", &seconds, 1.0f / 60.0f, 0.0f, 30.0f, "%.3f")) {
				uiKey_ = uiMotion_.DragKey(uiKeyTrack_, uiKey_, std::round(seconds * 60.0f) / 60.0f, key.value);
				done = true;
			}
			if (!done) {
				ImGui::SameLine();
				bool valueChanged = false;
				ImGui::SetNextItemWidth(260.0f);
				switch (info.kind) {
				case UIChannel::Kind::Float: valueChanged = ImGui::DragFloat("値##UIMotionKey", &key.value.v[0], 0.01f); break;
				case UIChannel::Kind::Vector2: valueChanged = ImGui::DragFloat2("値##UIMotionKey", &key.value.v[0], info.id == UIChannel::Id::Scale ? 0.01f : 1.0f); break;
				case UIChannel::Kind::Color: valueChanged = ImGui::ColorEdit4("値##UIMotionKey", &key.value.v[0]); break;
				case UIChannel::Kind::Bool: valueChanged = ImGui::Checkbox("値##UIMotionKey", &key.value.flag); break;
				case UIChannel::Kind::String: {
					std::array<char, 256> buffer = {};
					key.value.text.copy(buffer.data(), buffer.size() - 1);
					if (ImGui::InputText("値##UIMotionKey", buffer.data(), buffer.size())) { key.value.text = buffer.data(); valueChanged = true; }
					break;
				}
				}
				ImGui::SetItemTooltip("%s（%s）。保存してある値からのずれ", info.name, UIMotionAsset::ModeName(track.mode));
				if (valueChanged) { uiMotion_.SetKeyValue(uiKeyTrack_, uiKey_, key.value); }
				ImGui::SameLine();
				ImGui::SetNextItemWidth(110.0f);
				if (ImGui::BeginCombo("緩急##UIMotionKey", key.ease.c_str())) {
					for (const char* ease : UIEase::Names()) {
						if (ImGui::Selectable(ease, key.ease == ease)) { uiMotion_.SetEase(uiKeyTrack_, uiKey_, ease); }
					}
					ImGui::EndCombo();
				}
				ImGui::SetItemTooltip("このキーから次のキーまでの曲がり方");
				ImGui::SameLine();
				if (ImGui::SmallButton("消す##UIMotionKey")) {
					uiMotion_.RemoveKey(uiKeyTrack_, uiKey_);
					uiKey_ = -1;
				}
			}
		} else {
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("キーを選ぶと、ここで時刻・値・緩急を数で直せる");
		}
		ImGui::Dummy({ 1.0f, 2.0f });
		ImGui::EndChild();
#else
		(void)world;
		(void)height;
#endif
	}
}
