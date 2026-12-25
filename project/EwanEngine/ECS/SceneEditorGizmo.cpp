// SceneEditor の「Game」パネルの上の操作: Game / Debug ビューの切り替え・自由なカメラ・クリックで選ぶ・ギズモ
#include <numbers>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "SceneEditor.h"
#include "Components.h"
#include "CameraRig.h"
#include "EditorView.h"
#include "Hierarchy.h"
#include "Systems.h"
#include "3D/PrimitiveDrawer.h"
#include "Base/GraphicsDevice.h"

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
		/// <summary>「寄る」で寄るときの距離</summary>
		constexpr float kFocusDistance = 6.0f;
	}

	//=============================================================================
	// Debug ビューのカメラと選ぶ
	//=============================================================================


	// ===== 画面の点で選ぶ =====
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

	// ===== 自由なカメラをマウスとキーで動かす =====
	void SceneEditor::UpdateFreeCamera(World& world, RenderSystem* render, bool hovered) {
#ifdef USE_IMGUI
		ImGuiIO& io = ImGui::GetIO();
		EditorView::FreeCamera& camera = EditorView::GetCamera();

		// --- 押し始め ---
		// 右ボタン: 見回す＋WASDQE で飛ぶ（Unity と同じ）。絵の上で押し始めたときだけ
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { looking_ = true; }
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) { looking_ = false; }
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { panning_ = true; }
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) { panning_ = false; }

		// --- 見回す・飛ぶ・寄る ---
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

		// --- 画面と平行に動かす ---
		if (panning_) {
			// 中ボタン: 画面と平行に動かす。マウスに絵が付いてくる向き
			const float k = 0.02f * (std::max)(camera.speed / 0.15f, 0.2f);
			camera.position += EditorView::CameraRight() * (-io.MouseDelta.x * k) + EditorView::CameraUp() * (io.MouseDelta.y * k);
		}

		(void)world; (void)render;
#else
		(void)world; (void)render; (void)hovered;
#endif
	}

	// ===== 選んでいる物の手前へ寄る =====
	void SceneEditor::FocusSelected(World& world, RenderSystem* render) {
#ifdef USE_IMGUI
		EditorView::FreeCamera& camera = EditorView::GetCamera();
		// 選んでいる物へ寄る（向きはそのまま、手前に下がった所へ）
		{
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
		(void)world; (void)render;
#endif
	}

	//=============================================================================
	// Debug ビューの線
	//=============================================================================


	// ===== 選んだ物を囲む箱 =====
	void SceneEditor::DrawSelectionBox(World& world, RenderSystem* render) {
		Entity* entity = world.Find(selected_);
		const TransformComponent* t = entity ? entity->Get<TransformComponent>() : nullptr;
		MyMath::AABB bounds{};
		if (!t || !t->runtime.computed || !render || !render->GetLocalBounds(selected_, bounds)) { return; }
		// モデルの箱の8つの角をワールドへ。番号のビットが1つだけ違う角どうしが辺
		std::array<Vector3, 8> corners;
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

	// ===== 追うカメラとカメラのゾーンの線 =====
	void SceneEditor::DrawCameraRigs(World& world) {
		PrimitiveDrawer* lines = PrimitiveDrawer::GetInstance();
		auto cross = [&](const Vector3& p, float size, const MyMath::Vector4& color) {
			lines->DrawLine3d({ p.x - size, p.y, p.z }, { p.x + size, p.y, p.z }, color);
			lines->DrawLine3d({ p.x, p.y - size, p.z }, { p.x, p.y + size, p.z }, color);
			lines->DrawLine3d({ p.x, p.y, p.z - size }, { p.x, p.y, p.z + size }, color);
		};

		// --- 追うカメラ ---
		// 追うカメラ: 見る点（黄）・なりたい場所への線（薄い）・今のカメラへの線・壁に当たった所（赤）
		world.ForEach<CameraComponent, CameraFollowComponent>([&](Entity& entity, CameraComponent& camera, CameraFollowComponent& follow) {
			if (!camera.runtime.valid) { return; }
			const bool chosen = entity.GetId() == selected_;
			const auto& rt = follow.runtime;
			cross(rt.pivot, 0.15f, { 1.0f, 0.85f, 0.2f, 1.0f });
			lines->DrawLine3d(rt.pivot, rt.wanted, { 1.0f, 0.85f, 0.2f, chosen ? 0.6f : 0.3f });
			const MyMath::Matrix4x4 cameraWorld = MyMath::Inverse(camera.runtime.view);
			lines->DrawLine3d(rt.pivot, { cameraWorld.m[3][0], cameraWorld.m[3][1], cameraWorld.m[3][2] }, { 0.3f, 0.9f, 1.0f, chosen ? 1.0f : 0.6f });
			if (rt.hitWall) { cross(rt.wallPoint, 0.12f, { 1.0f, 0.3f, 0.25f, 1.0f }); }
		});

		// --- カメラのゾーン ---
		// ゾーン: 箱の 12 本（入っている・選んでいると濃く）
		world.ForEach<TransformComponent, CameraZoneComponent>([&](Entity& entity, TransformComponent& transform, CameraZoneComponent& zone) {
			if (!transform.runtime.computed) { return; }
			const bool strong = zone.runtime.inside || entity.GetId() == selected_;
			const MyMath::Vector4 color = zone.runtime.inside ? MyMath::Vector4{ 0.4f, 1.0f, 0.5f, 1.0f } : MyMath::Vector4{ 1.0f, 0.6f, 0.2f, strong ? 1.0f : 0.5f };
			std::array<Vector3, 8> corners;
			for (int i = 0; i < 8; ++i) {
				const Vector3 local = { (i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f };
				corners[i] = MyMath::TransformVectorByMatrix(local, transform.runtime.world);
			}
			for (int i = 0; i < 8; ++i) {
				for (int bit : { 1, 2, 4 }) {
					if (!(i & bit)) { lines->DrawLine3d(corners[i], corners[i | bit], color); }
				}
			}
		});
	}

	// ===== ゲームのカメラの視錐台 =====
	void SceneEditor::DrawGameCameraFrustum(World& world) {
		// ゲームのカメラ：RenderSystem::Draw と同じく、CameraSystem が決めた使うカメラ（見せる姿勢）
		const CameraComponent* camera = CameraRig::Used(world);
		if (!camera) { return; }

		// --- 8つの角をワールドへ ---
		// ビュー×射影の逆行列で、画面の箱（NDC）の角をワールドの位置に戻す
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		constexpr float kShowFar = 30.0f;
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		const float aspect = dx->GetHeight() > 0 ? static_cast<float>(dx->GetWidth()) / static_cast<float>(dx->GetHeight()) : 16.0f / 9.0f;
		const float farZ = (std::min)(camera->farZ, kShowFar);
		const Matrix4x4 projection = MyMath::MakePerspectiveFovMatrix(camera->runtime.fovDegrees * kDegToRad, aspect, camera->nearZ, farZ);
		const Matrix4x4 inverse = MyMath::Inverse(MyMath::Multiply(camera->runtime.view, projection));
		std::array<Vector3, 8> corners;
		for (int i = 0; i < 8; ++i) {
			const Vector3 ndc = { (i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : 0.0f }; // D3D の z は 0（近い面）〜1（遠い面）
			corners[i] = MyMath::TransformVectorByMatrix(ndc, inverse);
		}

		// --- 箱の辺と、目から近い面の角への線 ---
		PrimitiveDrawer* lines = PrimitiveDrawer::GetInstance();
		constexpr MyMath::Vector4 kColor = { 0.3f, 0.9f, 1.0f, 1.0f };
		for (int i = 0; i < 8; ++i) {
			for (int bit : {1, 2, 4}) {
				if (!(i & bit)) { lines->DrawLine3d(corners[i], corners[i | bit], kColor); }
			}
		}

		constexpr MyMath::Vector4 kEyeColor = { 0.3f, 0.9f, 1.0f, 0.5f };
		for (int i = 0; i < 4; ++i) {
			lines->DrawLine3d(camera->runtime.position, corners[i], kEyeColor);
		}
	}

	//=============================================================================
	// 内部の道具（帯のボタン）
	//=============================================================================


	namespace {
#ifdef USE_IMGUI
		/// <summary>帯のボタンの絵（ImGui のフォントにアイコンが無いので、三角・四角・棒で描く）</summary>
		enum class ToolbarIcon { Play, Stop, Keep, Pause, Step };

		// ===== ボタンの絵を描く =====
		void DrawToolbarIcon(ImDrawList* drawList, ToolbarIcon icon, ImVec2 min, float size, ImU32 color) {
			// 0〜1 の位置をボタンの中の画面の位置に
			auto at = [&](float x, float y) { return ImVec2(min.x + x * size, min.y + y * size); };
			switch (icon) {
			case ToolbarIcon::Play:
				drawList->AddTriangleFilled(at(0.34f, 0.24f), at(0.34f, 0.76f), at(0.76f, 0.5f), color);
				break;
			case ToolbarIcon::Stop:
				drawList->AddRectFilled(at(0.29f, 0.29f), at(0.71f, 0.71f), color, size * 0.04f);
				break;
			case ToolbarIcon::Pause:
				drawList->AddRectFilled(at(0.30f, 0.26f), at(0.43f, 0.74f), color);
				drawList->AddRectFilled(at(0.57f, 0.26f), at(0.70f, 0.74f), color);
				break;
			case ToolbarIcon::Step:
				// 1つ進める（三角と、止まる所の棒）
				drawList->AddTriangleFilled(at(0.28f, 0.26f), at(0.28f, 0.74f), at(0.60f, 0.5f), color);
				drawList->AddRectFilled(at(0.62f, 0.26f), at(0.72f, 0.74f), color);
				break;
			case ToolbarIcon::Keep: {
				// 持ち帰る（下向きの矢印と受け皿）
				const float thick = size * 0.08f;
				drawList->AddLine(at(0.5f, 0.20f), at(0.5f, 0.52f), color, thick);
				drawList->AddTriangleFilled(at(0.34f, 0.46f), at(0.66f, 0.46f), at(0.5f, 0.64f), color);
				const std::array<ImVec2, 4> tray = { at(0.24f, 0.58f), at(0.24f, 0.78f), at(0.76f, 0.78f), at(0.76f, 0.58f) };
				drawList->AddPolyline(tray.data(), static_cast<int>(tray.size()), color, ImDrawFlags_None, thick);
				break;
			}
			}
		}

		// ===== アイコンのボタン =====
		/// <summary>四角いアイコンのボタン。`lit` なら青く光らせる（今の状態）。押されたら true</summary>
		bool ToolbarButton(const char* id, ToolbarIcon icon, float size, bool enabled, bool lit, const char* tooltip) {
			ImGui::BeginDisabled(!enabled);
			const bool pressed = ImGui::InvisibleButton(id, { size, size });
			const bool hovered = ImGui::IsItemHovered();
			const bool held = ImGui::IsItemActive();
			ImGui::EndDisabled();
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) { ImGui::SetTooltip("%s", tooltip); }

			ImDrawList* drawList = ImGui::GetWindowDrawList();
			const ImVec2 min = ImGui::GetItemRectMin();
			const ImVec2 max = ImGui::GetItemRectMax();
			ImU32 background = ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
			if (lit) { background = held || hovered ? IM_COL32(70, 140, 245, 255) : IM_COL32(52, 120, 230, 255); }
			drawList->AddRectFilled(min, max, background, size * 0.18f);
			const ImU32 iconColor = enabled ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 255, 255, 70);
			DrawToolbarIcon(drawList, icon, min, size, iconColor);
			return pressed && enabled;
		}
#endif
	}

	//=============================================================================
	// Game パネルの上（ImGui）
	//=============================================================================


	// ===== 再生の帯 =====
	void SceneEditor::DrawGameViewToolbar(World& world, RenderSystem* render) {
#ifdef USE_IMGUI
		if (!playMode_) { return; }
		const PlayMode::State state = playMode_->GetState();
		const bool inPlay = playMode_->InPlay();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float size = ImGui::GetFrameHeight() * 1.2f;
		const float spacing = style.ItemSpacing.x;
		constexpr int kButtons = 5;
		const float groupWidth = size * kButtons + spacing * (kButtons - 1);

		// --- 帯の下地（パネルの幅いっぱい） ---
		const ImVec2 rowMin = ImGui::GetCursorScreenPos();
		const float rowWidth = ImGui::GetContentRegionAvail().x;
		ImGui::GetWindowDrawList()->AddRectFilled({ rowMin.x - style.WindowPadding.x, rowMin.y - 2.0f },
			{ rowMin.x + rowWidth + style.WindowPadding.x, rowMin.y + size + 2.0f }, ImGui::GetColorU32(ImGuiCol_MenuBarBg));

		// --- 真ん中: 再生・停止・持ち帰り・一時停止・コマ送り（Unity / TomoEngine と同じ並び） ---
		ImGui::SetCursorScreenPos({ rowMin.x + (std::max)((rowWidth - groupWidth) * 0.5f, 0.0f), rowMin.y });
		if (ToolbarButton("##play", ToolbarIcon::Play, size, state != PlayMode::State::kPlaying, inPlay,
			"再生（Ctrl+P）\nシーンをメモリに写してから始める。停止で戻る。一時停止中なら続きから")) {
			playMode_->RequestPlay();
		}
		ImGui::SameLine(0.0f, spacing);
		if (ToolbarButton("##stop", ToolbarIcon::Stop, size, inPlay, false, "停止（Ctrl+P）\n再生を始めたときの状態に全部戻す")) {
			playMode_->RequestStop();
		}
		ImGui::SameLine(0.0f, spacing);
		if (ToolbarButton("##keep", ToolbarIcon::Keep, size, inPlay, false,
			"持ち帰り（Ctrl+K）\n選んでいるエンティティの Transform を、停止しても残す\n（再生中に出した物は持ち帰れない）")) {
			playMode_->KeepTransforms(world, { selected_ });
		}
		ImGui::SameLine(0.0f, spacing);
		if (ToolbarButton("##pause", ToolbarIcon::Pause, size, state == PlayMode::State::kPlaying, state == PlayMode::State::kPaused,
			"一時停止（Ctrl+Shift+Space）\n何も動かない。再生で続きから")) {
			playMode_->Pause();
		}
		ImGui::SameLine(0.0f, spacing);
		if (ToolbarButton("##step", ToolbarIcon::Step, size, state == PlayMode::State::kPaused, false,
			"コマ送り（Ctrl+Alt+P）\n更新を1回だけ進める（一時停止中だけ）")) {
			playMode_->Step();
		}

		// --- 右: 描画の速さ（1秒に何回描いているか。ImGui が均して数えている） ---
		// ポリゴンはGameビューならカリングの後の数、Debugビューなら全部の数。
		std::array<char, 64> stats = {};
		if (render) {
			const double tris = static_cast<double>(render->GetLastTriangles());
			// 桁が多いと読みにくいので、1000で割って kM 単位にする
			if (tris >= 1'000'000.0) {
				std::snprintf(stats.data(), stats.size(), "%.0f FPS  %.2fM tris", ImGui::GetIO().Framerate, tris / 1'000'000.0);
			} else if (tris >= 1'000.0){
				std::snprintf(stats.data(), stats.size(), "%.0f FPS  %.1fk tris", ImGui::GetIO().Framerate, tris / 1'000.0);
			} else {
				std::snprintf(stats.data(), stats.size(), "%.0f FPS  %.0f tris", ImGui::GetIO().Framerate, tris);
			}
		} else {
			std::snprintf(stats.data(), stats.size(), "%.0f FPS", ImGui::GetIO().Framerate);
		}
		const float statsWidth = ImGui::CalcTextSize(stats.data()).x;
		ImGui::SameLine(0.0f, 0.0f);
		ImGui::SetCursorScreenPos({ rowMin.x + rowWidth - statsWidth, rowMin.y + (size - ImGui::GetTextLineHeight()) * 0.5f });
		ImGui::TextDisabled("%s", stats.data());
		if (render) {
			ImGui::SetItemTooltip("描いたポリゴンの数。ゲームビューはカメラに映るものだけ（視錐台カリング）、Debugビューは全部");
		}

		// --- 帯の下から絵が始まるように ---
		ImGui::SetCursorScreenPos({ rowMin.x, rowMin.y + size + style.ItemSpacing.y + 2.0f });
		ImGui::Dummy({ 0.0f, 0.0f });
#else
		(void)world;
		(void)render;
#endif
	}

	// ===== Game パネルの絵の上（ビューの切り替え・道具の帯・ギズモ・選ぶ） =====
	void SceneEditor::DrawGameViewOverlay(World& world, RenderSystem* render, float left, float top, float width, float height) {
#ifdef USE_IMGUI
		ImGuiIO& io = ImGui::GetIO();
		const bool inside = io.MousePos.x >= left && io.MousePos.y >= top && io.MousePos.x < left + width && io.MousePos.y < top + height;
		const bool hovered = inside && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
		ImDrawList* drawList = ImGui::GetWindowDrawList();

		// --- Game ビュー ⇔ Debug ビュー ---
		// Tab: Game ビュー ⇔ Debug ビュー（絵の上にマウスがあるか、Game パネルを選んでいる間。文字を打っている間は効かない）
		if ((hovered || ImGui::IsWindowFocused()) && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
			EditorView::SetMode(EditorView::IsDebug() ? EditorView::Mode::Game : EditorView::Mode::Debug);
		}

		gizmoWantsMouse_ = false;
		if (playMode_ && playMode_->InPlay()) {
			// 再生中は絵を色の枠で囲む（今いじった値が停止で戻ることが分かるように）。一時停止は黄色
			const ImU32 color = playMode_->IsPaused() ? IM_COL32(255, 200, 60, 220) : IM_COL32(80, 200, 255, 220);
			drawList->AddRect({ left, top }, { left + width, top + height }, color, 0.0f, 0, 3.0f);
		}
		if (!EditorView::IsDebug()) {
			drawList->AddText({ left + 8.0f, top + 6.0f }, IM_COL32(255, 255, 255, 140), "ゲームビュー  [Tab] で Debug ビュー");
			looking_ = false;
			panning_ = false;
			EditorView::SetEditorUsingKeys(false);
			return;
		}

		// --- ここから Debug ビュー: 自由なカメラ ---
		UpdateFreeCamera(world, render, hovered);
		// 右ボタンで飛んでいる間だけ、キーはカメラの物（ゲームの PlayerInput は読まない）
		EditorView::SetEditorUsingKeys(looking_);

		// 道具・寄るはボタンだけ（W / E / R / F のキーはゲームに渡す。Debug ビューでも遊べるように）

		// --- 道具の切り替えの帯（絵の左上） ---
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
		toolButton("移動", GizmoTool::Translate);
		toolButton("回転", GizmoTool::Rotate);
		toolButton("拡大縮小", GizmoTool::Scale);
		if (ImGui::SmallButton(localSpace_ ? "ローカル" : "ワールド")) { localSpace_ = !localSpace_; }
		ImGui::SetItemTooltip("ギズモの軸: ローカル = 物の向きの軸、ワールド = 世界の軸（拡大縮小はいつもローカル）");
		ImGui::SameLine();
		ImGui::BeginDisabled(!world.Find(selected_));
		if (ImGui::SmallButton("寄る")) { FocusSelected(world, render); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("選んでいる物の手前へカメラを動かす（向きはそのまま）");
		ImGui::SameLine();
		{
			const bool on = showGameFrustum_;
			if (on) { ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive)); }
			if (ImGui::SmallButton("視錐台")) { showGameFrustum_ = !showGameFrustum_; }
			if (on) { ImGui::PopStyleColor(); }
			ImGui::SetItemTooltip("ゲームのカメラの視錐台を表示する（Game　ビューでは、この外の物を描かない）"); 
			ImGui::SameLine();
		}
		ImGui::TextColored({ 1.0f, 0.85f, 0.3f, 1.0f }, "Debug ビュー  [Tab] でゲームビュー");
		ImGui::EndGroup();
		const bool overToolbar = ImGui::IsItemHovered();
		// 置く位置を戻す。戻したあとに何も置かずに窓を閉じると、ImGui は「位置だけ動かして窓を広げた」と見なして止まるので、空の物を置く
		ImGui::SetCursorScreenPos(cursorBefore);
		ImGui::Dummy({ 0.0f, 0.0f });
		drawList->AddText({ left + 8.0f, top + height - 22.0f }, IM_COL32(255, 255, 255, 120),
			"RMB: look + WASDQE fly (wheel: speed)  MMB: pan  Wheel: dolly  Click: select (again: next behind)  Ctrl: snap  /  other keys go to the game");

		// --- 線（選んだ物の箱・視錐台・カメラ） ---
		DrawSelectionBox(world, render);
		if (showGameFrustum_) { DrawGameCameraFrustum(world); }
		DrawCameraRigs(world);

		if (!EditorView::HasLastMatrices()) { return; }
		ImGuizmo::BeginFrame();
		ImGuizmo::SetOrthographic(false);
		ImGuizmo::SetDrawlist(drawList);
		ImGuizmo::SetRect(left, top, width, height);
		const Matrix4x4& view = EditorView::GetLastView();
		const Matrix4x4& projection = EditorView::GetLastProjection();

		// --- ギズモ ---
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
			const std::array<float, 3> snap = { snapValue, snapValue, snapValue };
			if (ImGuizmo::Manipulate(&view.m[0][0], &projection.m[0][0], operation, mode, &matrix.m[0][0], nullptr, io.KeyCtrl ? snap.data() : nullptr)) {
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
				static constexpr std::array<const char*, 3> kVerb = { "Move ", "Rotate ", "Scale " }; // GizmoTool の並びと同じ順
				history_.RecordModify(kVerb[static_cast<size_t>(tool_)] + entity->GetName(), std::move(gizmoBefore_), world);
				gizmoBefore_.clear();
			}
		} else {
			gizmoEditing_ = false;
		}

		// --- 向きを示す立方体 ---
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

		// --- クリックで選ぶ ---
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
