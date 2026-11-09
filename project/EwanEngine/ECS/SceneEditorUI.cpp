#include "SceneEditor.h"
#include "Hierarchy.h"
#include "UI/UIComponents.h"
#include "UI/UISystem.h"
#include "Debug/EditorPanels.h"
#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

/// エディタの UI パネル（docs/design/ui_editor.md の ②）。UI だけを描いた絵（UIPreview）を出し、
/// 上でクリックして選ぶ・つかんで動かす / 伸ばす・拡大と移動・縦横比と背景の切り替え。
/// 動かす中身は UIEdit（ImGui に依存しない。窓口の ui.drag と同じ関数）。

using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	const std::vector<std::pair<std::string, float>>& SceneEditor::UIAspects() {
		static const std::vector<std::pair<std::string, float>> kAspects = {
			{ "ウィンドウ", 0.0f }, { "16:9", 16.0f / 9.0f }, { "16:10", 16.0f / 10.0f }, { "4:3", 4.0f / 3.0f },
			{ "21:9", 21.0f / 9.0f }, { "9:16（縦）", 9.0f / 16.0f },
		};
		return kAspects;
	}

	float SceneEditor::UIRootWidth() const {
		const auto& aspects = UIAspects();
		const int index = (std::clamp)(uiView_.aspect, 0, static_cast<int>(aspects.size()) - 1);
		const float aspect = aspects[index].second;
		return aspect > 0.0f ? UILayout::kReferenceHeight * aspect : UILayout::RootWidthForScreen();
	}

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
	namespace {
		constexpr float kHandleSize = 8.0f;
		constexpr ImU32 kSelectColor = IM_COL32(255, 210, 60, 255);
		constexpr ImU32 kParentColor = IM_COL32(120, 200, 255, 140);
		constexpr ImU32 kGuideColor = IM_COL32(255, 80, 200, 230);
		constexpr ImU32 kCanvasColor = IM_COL32(255, 255, 255, 90);

		/// <summary>つかむ所の点（画面の座標）と、その名前</summary>
		struct HandlePoint {
			UIEdit::Handle handle;
			ImVec2 position;
		};

		std::vector<HandlePoint> HandlePoints(const ImVec2& a, const ImVec2& b) {
			const float cx = (a.x + b.x) * 0.5f, cy = (a.y + b.y) * 0.5f;
			return {
				{ UIEdit::Handle::TopLeft, a }, { UIEdit::Handle::Top, { cx, a.y } }, { UIEdit::Handle::TopRight, { b.x, a.y } },
				{ UIEdit::Handle::Left, { a.x, cy } }, { UIEdit::Handle::Right, { b.x, cy } },
				{ UIEdit::Handle::BottomLeft, { a.x, b.y } }, { UIEdit::Handle::Bottom, { cx, b.y } }, { UIEdit::Handle::BottomRight, b },
			};
		}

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

	void SceneEditor::DrawUIPanel(World& world) {
#ifdef USE_IMGUI
		bool contentVisible = false;
		// 初めて開くとき（imgui.ini に配置が無く、Engine の隣にも重ねられなかったとき）は、真ん中に広めに出す
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos({ viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f }, ImGuiCond_FirstUseEver, { 0.5f, 0.5f });
		ImGui::SetNextWindowSize({ viewport->WorkSize.x * 0.55f, viewport->WorkSize.y * 0.6f }, ImGuiCond_FirstUseEver);
		// 「ゲームの絵」を背景にしている間だけ、ゲームの絵に UI を描かない（下で決め直す）
		UISystem::hideOnScreen = false;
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

		// ---- 帯: 縦横比・拡大・背景・グリッド ----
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
		const char* kBackgrounds[] = { "単色", "ゲームの絵" };
		if (ImGui::Combo("##UIBackground", &background, kBackgrounds, 2)) { uiView_.gameBackground = background == 1; }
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
		if (!uiHasSystem_) {
			ImGui::TextColored({ 1.0f, 0.6f, 0.3f, 1.0f }, "このシーンの \"systems\" に UI が無い（UI の部品を付けると入る）");
		}

		// ---- 絵の場所: 枠に収まる大きさ × 拡大、真ん中 + 移動 ----
		const ImVec2 available = ImGui::GetContentRegionAvail();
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

		// ---- 拡大（ホイール。カーソルの下の点はそのまま）と移動（中ボタン） ----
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

		// ---- 選んでいる UI の四角 ----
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

		// ---- 左クリック: つかむ所なら動かし始める。そうでなければ選ぶ（同じ点をもう一度で奥の物）して、そのまま動かせる ----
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
				uiBefore_ = { EditorHistory::Capture(*target) };
			}
		}

		// ---- つかんでいる間 ----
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
				if (uiDragMoved_) { history_.RecordModify("Move UI " + target->GetName(), std::move(uiBefore_), world); }
				uiBefore_.clear();
				uiDragging_ = false;
				uiGuides_.clear();
			}
		}

		// ---- 重ねて描く: 親の四角・選んだ四角・つかむ所・アンカーの印・吸い付いた線 ----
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
			const Vector2 corners[4] = { rect.anchorMin, { rect.anchorMax.x, rect.anchorMin.y }, { rect.anchorMin.x, rect.anchorMax.y }, rect.anchorMax };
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
		drawList->PopClipRect();

		// 下の端に、今の四角の値
		if (hasSelection) {
			char text[160];
			snprintf(text, sizeof(text), "%s  x %.0f  y %.0f  w %.0f  h %.0f", selected->GetName().c_str(), selectedRect.min.x, selectedRect.min.y, selectedRect.size.x, selectedRect.size.y);
			drawList->AddText({ imageMin.x + 8.0f, imageMin.y + available.y - 22.0f }, IM_COL32(255, 255, 255, 200), text);
		} else {
			drawList->AddText({ imageMin.x + 8.0f, imageMin.y + available.y - 22.0f }, IM_COL32(255, 255, 255, 140),
				"クリックで選ぶ（もう一度で奥の物）・つかんで動かす・角と辺で伸ばす（Shift で縦横比）・ホイールで拡大・中ボタンで移動");
		}
		ImGui::End();
#else
		(void)world;
#endif
	}
}
