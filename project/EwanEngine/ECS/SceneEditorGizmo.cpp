// SceneEditor の「Game」パネルの上の操作: Game / Debug ビューの切り替え・自由なカメラ・クリックで選ぶ・ギズモ
#include "SceneEditor.h"
#include "Components.h"
#include "EditorView.h"
#include "Hierarchy.h"
#include "Systems.h"
#include "3D/PrimitiveDrawer.h"
#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/ImGuizmo/ImGuizmo.h"
#endif

using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine {

	namespace {
		/// <summary>同じ点を選び直したとみなす近さ（画面の割合）</summary>
		constexpr float kSamePickDistance = 0.004f;
		/// <summary>見回す速さ（マウス1ピクセルあたりの度）</summary>
		constexpr float kLookDegreesPerPixel = 0.2f;
		/// <summary>F で寄るときの距離</summary>
		constexpr float kFocusDistance = 6.0f;
	}

	Entity* SceneEditor::PickAt(World& world, RenderSystem* render, float u, float v) {
		Vector3 origin, direction;
		if (!render || !EditorView::ScreenRay(u, v, origin, direction)) { return nullptr; }
		const std::vector<RenderSystem::PickHit> hits = render->Pick(world, origin, direction);
		const bool samePoint = std::abs(u - lastPickU_) < kSamePickDistance && std::abs(v - lastPickV_) < kSamePickDistance;
		lastPickU_ = u;
		lastPickV_ = v;
		if (hits.empty()) {
			selected_ = kInvalidEntity;
			return nullptr;
		}
		// 同じ点をもう一度選んだら、今選んでいる物の次（奥）へ。最後まで行ったら手前に戻る
		size_t index = 0;
		if (samePoint) {
			for (size_t i = 0; i < hits.size(); ++i) {
				if (hits[i].entity == selected_) { index = (i + 1) % hits.size(); break; }
			}
		}
		selected_ = hits[index].entity;
		return world.Find(selected_);
	}

	void SceneEditor::UpdateFreeCamera(World& world, RenderSystem* render, bool hovered) {
#ifdef USE_IMGUI
		ImGuiIO& io = ImGui::GetIO();
		EditorView::FreeCamera& camera = EditorView::GetCamera();

		// 右ボタン: 見回す＋WASDQE で飛ぶ（Unity と同じ）。絵の上で押し始めたときだけ
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { looking_ = true; }
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) { looking_ = false; }
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { panning_ = true; }
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) { panning_ = false; }

		if (looking_) {
			camera.yawDegrees += io.MouseDelta.x * kLookDegreesPerPixel;
			camera.pitchDegrees = (std::clamp)(camera.pitchDegrees + io.MouseDelta.y * kLookDegreesPerPixel, -89.0f, 89.0f);
			// 時間は1回の描画ごとの量（エディタのカメラはゲームの時間ではない。速さはホイールで変える）
			const float speed = camera.speed * (io.KeyShift ? 3.0f : 1.0f);
			Vector3 move = { 0.0f, 0.0f, 0.0f };
			if (ImGui::IsKeyDown(ImGuiKey_W)) { move += EditorView::CameraForward(); }
			if (ImGui::IsKeyDown(ImGuiKey_S)) { move -= EditorView::CameraForward(); }
			if (ImGui::IsKeyDown(ImGuiKey_D)) { move += EditorView::CameraRight(); }
			if (ImGui::IsKeyDown(ImGuiKey_A)) { move -= EditorView::CameraRight(); }
			if (ImGui::IsKeyDown(ImGuiKey_E)) { move.y += 1.0f; }
			if (ImGui::IsKeyDown(ImGuiKey_Q)) { move.y -= 1.0f; }
			camera.position += move * speed;
			// 右ボタンを押している間のホイールは、飛ぶ速さ
			if (io.MouseWheel != 0.0f) { camera.speed = (std::clamp)(camera.speed * (io.MouseWheel > 0.0f ? 1.25f : 0.8f), 0.01f, 5.0f); }
		} else if (hovered && io.MouseWheel != 0.0f) {
			// ホイールだけなら前後に寄る
			camera.position += EditorView::CameraForward() * (io.MouseWheel * 1.0f);
		}
		if (panning_) {
			// 中ボタン: 画面と平行に動かす。マウスに絵が付いてくる向き
			const float k = 0.02f * (std::max)(camera.speed / 0.15f, 0.2f);
			camera.position += EditorView::CameraRight() * (-io.MouseDelta.x * k) + EditorView::CameraUp() * (io.MouseDelta.y * k);
		}

		// F: 選んでいる物へ寄る（向きはそのまま、手前に下がった所へ）
		if (hovered && !looking_ && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
			if (Entity* entity = world.Find(selected_)) {
				if (const TransformComponent* t = entity->Get<TransformComponent>(); t && t->runtime.computed) {
					const Vector3 target = t->GetWorldPosition();
					float distance = kFocusDistance;
					MyMath::AABB bounds{};
					if (render && render->GetLocalBounds(selected_, bounds)) {
						// 大きい物は離れて見る
						distance = (std::max)(distance, MyMath::Length(bounds.max - bounds.min) * 1.5f);
					}
					camera.position = target - EditorView::CameraForward() * distance;
				}
			}
		}
#else
		(void)world; (void)render; (void)hovered;
#endif
	}

	void SceneEditor::DrawSelectionBox(World& world, RenderSystem* render) {
		Entity* entity = world.Find(selected_);
		const TransformComponent* t = entity ? entity->Get<TransformComponent>() : nullptr;
		MyMath::AABB bounds{};
		if (!t || !t->runtime.computed || !render || !render->GetLocalBounds(selected_, bounds)) { return; }
		// モデルの箱の8つの角をワールドへ。番号のビットが1つだけ違う角どうしが辺
		Vector3 corners[8];
		for (int i = 0; i < 8; ++i) {
			const Vector3 local = { (i & 1) ? bounds.max.x : bounds.min.x, (i & 2) ? bounds.max.y : bounds.min.y, (i & 4) ? bounds.max.z : bounds.min.z };
			corners[i] = MyMath::TransformVectorByMatrix(local, t->runtime.world);
		}
		constexpr MyMath::Vector4 kColor = { 1.0f, 0.85f, 0.2f, 1.0f };
		for (int i = 0; i < 8; ++i) {
			for (int bit : { 1, 2, 4 }) {
				if (!(i & bit)) { PrimitiveDrawer::GetInstance()->DrawLine3d(corners[i], corners[i | bit], kColor); }
			}
		}
	}

	bool SceneEditor::DrawPlayControls(World& world, float left, float top, float width) {
#ifdef USE_IMGUI
		if (!playMode_) { return false; }
		const PlayMode::State state = playMode_->GetState();
		const bool inPlay = playMode_->InPlay();
		const ImGuiStyle& style = ImGui::GetStyle();
		const char* labels[] = { "Play", "Pause", "Step", "Stop", "Keep" };
		float groupWidth = 0.0f;
		for (const char* label : labels) { groupWidth += ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f + style.ItemSpacing.x; }

		const ImVec2 cursorBefore = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos({ left + (width - groupWidth) * 0.5f, top + 6.0f });
		ImGui::BeginGroup();
		auto lit = [](bool on) { if (on) { ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive)); } return on; };
		// 再生: 編集中なら今のシーンを写してから、一時停止中なら続きから
		const bool playing = lit(state == PlayMode::State::kPlaying);
		if (ImGui::SmallButton("Play")) { playMode_->RequestPlay(); }
		if (playing) { ImGui::PopStyleColor(); }
		ImGui::SetItemTooltip("Ctrl+P  play (the scene is saved in memory; Stop brings it back)");
		ImGui::SameLine();
		const bool paused = lit(state == PlayMode::State::kPaused);
		ImGui::BeginDisabled(state != PlayMode::State::kPlaying);
		if (ImGui::SmallButton("Pause")) { playMode_->Pause(); }
		ImGui::EndDisabled();
		if (paused) { ImGui::PopStyleColor(); }
		ImGui::SetItemTooltip("Ctrl+Shift+P  pause (nothing moves; Play resumes)");
		ImGui::SameLine();
		ImGui::BeginDisabled(state != PlayMode::State::kPaused);
		if (ImGui::SmallButton("Step")) { playMode_->Step(); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Ctrl+Alt+P  advance one update (only while paused)");
		ImGui::SameLine();
		ImGui::BeginDisabled(!inPlay);
		if (ImGui::SmallButton("Stop")) { playMode_->RequestStop(); }
		ImGui::SetItemTooltip("Ctrl+P  stop and bring everything back to when Play started");
		ImGui::SameLine();
		if (ImGui::SmallButton("Keep")) { playMode_->KeepTransforms(world, { selected_ }); }
		ImGui::SetItemTooltip("Ctrl+K  keep the selected entity's Transform through Stop\n(entities spawned while playing cannot be kept)");
		ImGui::EndDisabled();
		ImGui::EndGroup();
		const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
		// 置く位置を戻す（戻したあとに何も置かずに窓を閉じると ImGui が止まるので、空の物を置く）
		ImGui::SetCursorScreenPos(cursorBefore);
		ImGui::Dummy({ 0.0f, 0.0f });
		return hovered;
#else
		(void)world; (void)left; (void)top; (void)width;
		return false;
#endif
	}

	void SceneEditor::DrawGameViewOverlay(World& world, RenderSystem* render, float left, float top, float width, float height) {
#ifdef USE_IMGUI
		ImGuiIO& io = ImGui::GetIO();
		const bool inside = io.MousePos.x >= left && io.MousePos.y >= top && io.MousePos.x < left + width && io.MousePos.y < top + height;
		const bool hovered = inside && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
		ImDrawList* drawList = ImGui::GetWindowDrawList();

		// Tab: Game ビュー ⇔ Debug ビュー（絵の上にマウスがあるか、Game パネルを選んでいる間。文字を打っている間は効かない）
		if ((hovered || ImGui::IsWindowFocused()) && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
			EditorView::SetMode(EditorView::IsDebug() ? EditorView::Mode::Game : EditorView::Mode::Debug);
		}

		gizmoWantsMouse_ = false;
		// 再生・停止のボタン（絵の上の真ん中。どちらのビューでも）
		const bool overPlayControls = DrawPlayControls(world, left, top, width);
		if (playMode_ && playMode_->InPlay()) {
			// 再生中は絵を色の枠で囲む（今いじった値が停止で戻ることが分かるように）。一時停止は黄色
			const ImU32 color = playMode_->IsPaused() ? IM_COL32(255, 200, 60, 220) : IM_COL32(80, 200, 255, 220);
			drawList->AddRect({ left, top }, { left + width, top + height }, color, 0.0f, 0, 3.0f);
		}
		if (!EditorView::IsDebug()) {
			drawList->AddText({ left + 8.0f, top + 6.0f }, IM_COL32(255, 255, 255, 140), "GAME VIEW  [Tab] debug view");
			looking_ = false;
			panning_ = false;
			return;
		}

		// ---- ここから Debug ビュー ----
		UpdateFreeCamera(world, render, hovered);

		// W / E / R: 道具（右ボタンで飛んでいる間は移動のキーなので変えない）
		if (hovered && !looking_ && !io.WantTextInput) {
			if (ImGui::IsKeyPressed(ImGuiKey_W, false)) { tool_ = GizmoTool::Translate; }
			if (ImGui::IsKeyPressed(ImGuiKey_E, false)) { tool_ = GizmoTool::Rotate; }
			if (ImGui::IsKeyPressed(ImGuiKey_R, false)) { tool_ = GizmoTool::Scale; }
		}

		// 道具の切り替えの帯（絵の左上）
		const ImVec2 cursorBefore = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos({ left + 6.0f, top + 6.0f });
		ImGui::BeginGroup();
		auto toolButton = [&](const char* label, GizmoTool tool) {
			const bool active = tool_ == tool;
			if (active) { ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive)); }
			if (ImGui::SmallButton(label)) { tool_ = tool; }
			if (active) { ImGui::PopStyleColor(); }
			ImGui::SameLine();
		};
		toolButton("Move (W)", GizmoTool::Translate);
		toolButton("Rotate (E)", GizmoTool::Rotate);
		toolButton("Scale (R)", GizmoTool::Scale);
		if (ImGui::SmallButton(localSpace_ ? "Local" : "World")) { localSpace_ = !localSpace_; }
		ImGui::SetItemTooltip("Gizmo axes: Local = the object's own axes, World = world axes (Scale is always local)");
		ImGui::SameLine();
		ImGui::TextColored({ 1.0f, 0.85f, 0.3f, 1.0f }, "DEBUG VIEW  [Tab] game view");
		ImGui::EndGroup();
		const bool overToolbar = ImGui::IsItemHovered() || overPlayControls;
		// 置く位置を戻す。戻したあとに何も置かずに窓を閉じると、ImGui は「位置だけ動かして窓を広げた」と見なして止まるので、空の物を置く
		ImGui::SetCursorScreenPos(cursorBefore);
		ImGui::Dummy({ 0.0f, 0.0f });
		drawList->AddText({ left + 8.0f, top + height - 22.0f }, IM_COL32(255, 255, 255, 120),
			"RMB: look + WASDQE fly (wheel: speed)  MMB: pan  Wheel: dolly  F: focus  Click: select (again: next behind)  Ctrl: snap");

		DrawSelectionBox(world, render);

		if (!EditorView::HasLastMatrices()) { return; }
		ImGuizmo::BeginFrame();
		ImGuizmo::SetOrthographic(false);
		ImGuizmo::SetDrawlist(drawList);
		ImGuizmo::SetRect(left, top, width, height);
		const Matrix4x4& view = EditorView::GetLastView();
		const Matrix4x4& projection = EditorView::GetLastProjection();

		// ギズモ（選んでいる物に Transform があれば）。行列は、絵を描いたときと同じビュー・射影
		bool gizmoOver = false;
		Entity* entity = world.Find(selected_);
		TransformComponent* transform = entity ? entity->Get<TransformComponent>() : nullptr;
		if (transform && transform->runtime.computed) {
			// 元に戻すための写し。動かし始めた瞬間には値がもう変わっているので、動かしていない間は毎回取っておく
			std::vector<EditorHistory::Snapshot> frameBefore;
			if (!gizmoEditing_) { frameBefore = { EditorHistory::Capture(*entity) }; }

			// エンジンの行列は行ベクトルの流儀（4行目が位置）。ImGuizmo も同じ並び（要素 12〜14 が位置）なので、そのまま渡せる
			Matrix4x4 matrix = transform->runtime.world;
			const ImGuizmo::OPERATION operation = tool_ == GizmoTool::Translate ? ImGuizmo::TRANSLATE
				: tool_ == GizmoTool::Rotate ? ImGuizmo::ROTATE : ImGuizmo::SCALE;
			// 拡大はいつも自分の軸で（ワールドの軸で伸ばすと、回っている物がゆがむ）
			const ImGuizmo::MODE mode = (localSpace_ || tool_ == GizmoTool::Scale) ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
			// Ctrl でスナップ: 0.5 ずつ・15 度ずつ・0.1 倍ずつ
			const float snapValue = tool_ == GizmoTool::Translate ? 0.5f : tool_ == GizmoTool::Rotate ? 15.0f : 0.1f;
			const float snap[3] = { snapValue, snapValue, snapValue };
			if (ImGuizmo::Manipulate(&view.m[0][0], &projection.m[0][0], operation, mode, &matrix.m[0][0], nullptr, io.KeyCtrl ? snap : nullptr)) {
				Hierarchy::SetWorldMatrix(world, *entity, matrix);
			}
			gizmoOver = ImGuizmo::IsOver() || ImGuizmo::IsUsing();

			// 掴んでから離すまでを1つの手順に
			const bool using_ = ImGuizmo::IsUsing();
			if (using_ && !gizmoEditing_) {
				gizmoEditing_ = true;
				gizmoBefore_ = std::move(frameBefore);
			} else if (!using_ && gizmoEditing_) {
				gizmoEditing_ = false;
				static constexpr const char* kVerb[] = { "Move ", "Rotate ", "Scale " };
				history_.RecordModify(kVerb[static_cast<int>(tool_)] + entity->GetName(), std::move(gizmoBefore_), world);
				gizmoBefore_.clear();
			}
		} else {
			gizmoEditing_ = false;
		}

		// 向きを示す立方体（右上）。面・角をクリックするとその向きへ、ドラッグで回す。回る中心は選んだ物（無ければ前方 8）
		{
			constexpr float kCubeSize = 110.0f;
			const ImVec2 cubePos = { left + width - kCubeSize - 8.0f, top + 30.0f };
			const EditorView::FreeCamera& camera = EditorView::GetCamera();
			float pivotDistance = 8.0f;
			if (transform && transform->runtime.computed) {
				pivotDistance = (std::max)(MyMath::Length(transform->GetWorldPosition() - camera.position), 0.5f);
			}
			Matrix4x4 cubeView = EditorView::CameraView();
			// この版は中でカメラの行列を読み直すだけで、模型の行列は使わない（単位行列を渡す）
			Matrix4x4 unusedModel = MyMath::MakeIdentity4x4();
			ImGuizmo::ViewManipulate(&cubeView.m[0][0], &projection.m[0][0], ImGuizmo::TRANSLATE, ImGuizmo::WORLD,
				&unusedModel.m[0][0], pivotDistance, cubePos, { kCubeSize, kCubeSize }, IM_COL32(20, 20, 30, 90));
			// 立方体が向きを変えたら、自由なカメラに写す（ImGuizmo はビュー行列を直接書き換えるので、ワールドに戻して位置と向きを取り出す）
			const Matrix4x4 currentView = EditorView::CameraView();
			bool changed = false;
			for (int r = 0; r < 4 && !changed; ++r) {
				for (int c = 0; c < 4; ++c) {
					if (std::abs(cubeView.m[r][c] - currentView.m[r][c]) > 1e-5f) { changed = true; break; }
				}
			}
			if (changed) { EditorView::CopyFromWorld(MyMath::Inverse(cubeView), camera.fovDegrees); }
			overViewCube_ = io.MousePos.x >= cubePos.x && io.MousePos.y >= cubePos.y && io.MousePos.x < cubePos.x + kCubeSize && io.MousePos.y < cubePos.y + kCubeSize;
			gizmoOver |= ImGuizmo::IsViewManipulateHovered() || ImGuizmo::IsUsingViewManipulate() || overViewCube_;
		}

		// 次のフレームのエンジンへ: ギズモか立方体の上なら、絵の上のクリックを受け止める見えないボタンを置かない
		// （ImGuizmo は「ImGui のほかの物の上ではない」ときだけ掴み始める。ボタンがあるといつも「上」になって掴めない）
		gizmoWantsMouse_ = gizmoOver;

		// クリックで選ぶ（ギズモ・立方体・道具の帯の上ではない所で、ドラッグせずに離したとき）
		if (hovered && !gizmoOver && !overToolbar && ImGui::IsMouseReleased(ImGuiMouseButton_Left)
			&& ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x == 0.0f && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y == 0.0f) {
			PickAt(world, render, (io.MousePos.x - left) / width, (io.MousePos.y - top) / height);
		}
#else
		(void)world; (void)render; (void)left; (void)top; (void)width; (void)height;
#endif
	}
}
