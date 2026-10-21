#include "StageEditor.h"
#ifdef _DEBUG
#include "CameraView.h"
#include "Stage.h"
#include "Debug/ImGuiManager.h"
#include "externals/imgui/imgui_internal.h"
#include <algorithm>
#include <cmath>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	float ViewHalfHeight(const Camera& camera) {
		return ViewHalfSize(camera).y;
	}

	ImVec2 ToImVec2(const Vector2& v) { return { v.x, v.y }; }

	/// <summary>カメラを寄せられる・引ける範囲（z）</summary>
	constexpr float kNearestCameraZ = -8.0f;
	constexpr float kFarthestCameraZ = -150.0f;
	/// <summary>ホイール1目盛りで寄る・引く量</summary>
	constexpr float kZoomStep = 3.0f;

	/// <summary>敵・開始位置の印の大きさ（ワールド単位の半分の幅と高さ）</summary>
	constexpr float kMarkerHalfWidth = 0.8f;
	constexpr float kMarkerHeight = 3.0f;
}

Vector2 StageEditor::ScreenToWorld(const Vector2& screen, const Camera& camera) const {
	// Debug ではゲームの絵は「Game」パネルの中に縮めて出ているので、その枠の中の位置に直してから写す
	const GameViewRect& view = GetGameViewRect();
	const float ndcX = (screen.x - view.left) / view.width * 2.0f - 1.0f;
	const float ndcY = 1.0f - (screen.y - view.top) / view.height * 2.0f;
	const float halfHeight = ViewHalfHeight(camera);
	const float halfWidth = halfHeight * camera.aspectRatio;
	return { camera.translation_.x + ndcX * halfWidth, camera.translation_.y + ndcY * halfHeight };
}

Vector2 StageEditor::WorldToScreen(const Vector2& world, const Camera& camera) const {
	const GameViewRect& view = GetGameViewRect();
	const float halfHeight = ViewHalfHeight(camera);
	const float halfWidth = halfHeight * camera.aspectRatio;
	const float ndcX = (world.x - camera.translation_.x) / halfWidth;
	const float ndcY = (world.y - camera.translation_.y) / halfHeight;
	return { view.left + (ndcX + 1.0f) * 0.5f * view.width, view.top + (1.0f - ndcY) * 0.5f * view.height };
}

int StageEditor::FindEnemyNear(const Stage& stage, const Vector2& world) const {
	const auto& enemies = stage.GetEnemySpawns();
	for (int i = static_cast<int>(enemies.size()) - 1; i >= 0; --i) {
		// 印の真ん中（足元から半分の高さ）との距離で見る
		const float dx = world.x - enemies[i].position.x;
		const float dy = world.y - (enemies[i].position.y + kMarkerHeight * 0.5f);
		if (dx * dx + dy * dy <= enemyPickRadius_ * enemyPickRadius_) {
			return i;
		}
	}
	return -1;
}

Vector2 StageEditor::PlacementPosition(const Vector2& world) const {
	if (!snapToTile_) {
		return world;
	}
	return Stage::TileFootPosition(Stage::ToTile(world.x), Stage::ToTile(world.y));
}

void StageEditor::Update(Camera& camera) {
	const ImGuiIO& io = ImGui::GetIO();

	// キーでカメラを動かす（文字の入力欄に打ち込んでいるときは動かさない）
	if (!io.WantTextInput) {
		Input* input = Input::GetInstance();
		const float speed = cameraSpeed_ * ViewHalfHeight(camera) * 2.0f;
		if (input->PushKey(DIK_A) || input->PushKey(DIK_LEFT)) {
			camera.translation_.x -= speed;
		}
		if (input->PushKey(DIK_D) || input->PushKey(DIK_RIGHT)) {
			camera.translation_.x += speed;
		}
		if (input->PushKey(DIK_W) || input->PushKey(DIK_UP)) {
			camera.translation_.y += speed;
		}
		if (input->PushKey(DIK_S) || input->PushKey(DIK_DOWN)) {
			camera.translation_.y -= speed;
		}
	}

	camera.rotation_ = { 0.0f, 0.0f, 0.0f };
	camera.UpdateMatrix();
	camera.TransferMatrix();
}

void StageEditor::HandleMouse(Stage& stage, Camera& camera) {
	const ImGuiIO& io = ImGui::GetIO();
	const GameViewRect& view = GetGameViewRect();

	// ゲームの絵の上にカーソルがあるときだけ操作する（パネルや余白の上では何もしない）
	isCursorInWorld_ = view.isHovered && view.width > 0.0f && view.height > 0.0f;
	if (!isCursorInWorld_) {
		return;
	}

	// --- カメラ ---
	const float halfHeight = ViewHalfHeight(camera);
	// ホイールボタンでドラッグ: つかんだ点がカーソルについてくるように動かす
	if (io.MouseDown[2]) {
		const float worldPerPixel = halfHeight * 2.0f / view.height;
		camera.translation_.x -= io.MouseDelta.x * worldPerPixel;
		camera.translation_.y += io.MouseDelta.y * worldPerPixel;
	}
	// ホイール: 奥に回すと寄る
	if (io.MouseWheel != 0.0f) {
		camera.translation_.z = std::clamp(camera.translation_.z + io.MouseWheel * kZoomStep, kFarthestCameraZ, kNearestCameraZ);
	}
	camera.UpdateMatrix();
	camera.TransferMatrix();

	cursorWorld_ = ScreenToWorld({ io.MousePos.x, io.MousePos.y }, camera);
	const int tileX = Stage::ToTile(cursorWorld_.x);
	const int tileY = Stage::ToTile(cursorWorld_.y);

	// --- 左: 置く ---
	switch (tool_) {
	case Tool::kBlock:
		// 押している間ずっと置く（ドラッグで地面を一気に引けるように）
		if (io.MouseDown[0]) {
			stage.SetTile(tileX, tileY, Stage::Tile::kBlock);
		}
		break;
	case Tool::kEnemy:
		// 1回のクリックで1体（ドラッグで同じ場所に何体も重ならないように）
		if (io.MouseClicked[0]) {
			stage.GetEnemySpawns().push_back({ enemyType_, PlacementPosition(cursorWorld_) });
		}
		break;
	case Tool::kPlayerStart:
		if (io.MouseDown[0]) {
			stage.SetPlayerStart(PlacementPosition(cursorWorld_));
		}
		break;
	}

	// --- 右: 消す。敵の印の上なら敵、そうでなければブロック ---
	if (io.MouseDown[1]) {
		const int enemyIndex = FindEnemyNear(stage, cursorWorld_);
		if (enemyIndex >= 0) {
			auto& enemies = stage.GetEnemySpawns();
			enemies.erase(enemies.begin() + enemyIndex);
		} else {
			stage.SetTile(tileX, tileY, Stage::Tile::kEmpty);
		}
	}
}

void StageEditor::SetFilePath(const std::string& path) {
	strcpy_s(filePath_, path.c_str());
	message_.clear();
}

void StageEditor::DrawImGui(Stage& stage, Camera& camera) {
	HandleMouse(stage, camera);
	DrawOverlay(stage, camera);
	DrawPanel(stage);
}

void StageEditor::DrawOverlay(const Stage& stage, const Camera& camera) {
	const GameViewRect& view = GetGameViewRect();
	if (view.width <= 0.0f || view.height <= 0.0f) {
		return;
	}
	// 一番手前に描く。ゲームの絵の枠からはみ出さないように切り抜く
	ImDrawList* drawList = ImGui::GetForegroundDrawList();
	drawList->PushClipRect({ view.left, view.top }, { view.left + view.width, view.top + view.height }, false);

	auto worldRect = [&](const Vector2& a, const Vector2& b, ImU32 color, bool filled, float thickness = 1.0f) {
		const Vector2 screenA = WorldToScreen(a, camera);
		const Vector2 screenB = WorldToScreen(b, camera);
		const ImVec2 min = { (std::min)(screenA.x, screenB.x), (std::min)(screenA.y, screenB.y) };
		const ImVec2 max = { (std::max)(screenA.x, screenB.x), (std::max)(screenA.y, screenB.y) };
		if (filled) {
			drawList->AddRectFilled(min, max, color);
		} else {
			drawList->AddRect(min, max, color, 0.0f, 0, thickness);
		}
	};

	const float tile = Stage::kTileSize;
	const float worldWidth = stage.GetWorldWidth();
	const float worldHeight = stage.GetWorldHeight();

	// --- 格子（画面に見えている範囲だけ） ---
	if (showGrid_) {
		const Vector2 topLeft = ScreenToWorld({ view.left, view.top }, camera);
		const Vector2 bottomRight = ScreenToWorld({ view.left + view.width, view.top + view.height }, camera);
		const int minX = (std::max)(0, Stage::ToTile(topLeft.x));
		const int maxX = (std::min)(stage.GetWidth(), Stage::ToTile(bottomRight.x) + 1);
		const int minY = (std::max)(0, Stage::ToTile(bottomRight.y));
		const int maxY = (std::min)(stage.GetHeight(), Stage::ToTile(topLeft.y) + 1);
		const ImU32 gridColor = IM_COL32(255, 255, 255, 40);
		for (int x = minX; x <= maxX; ++x) {
			drawList->AddLine(ToImVec2(WorldToScreen({ x * tile, 0.0f }, camera)), ToImVec2(WorldToScreen({ x * tile, worldHeight }, camera)), gridColor);
		}
		for (int y = minY; y <= maxY; ++y) {
			drawList->AddLine(ToImVec2(WorldToScreen({ 0.0f, y * tile }, camera)), ToImVec2(WorldToScreen({ worldWidth, y * tile }, camera)), gridColor);
		}
	}

	// --- ステージの外枠 ---
	worldRect({ 0.0f, 0.0f }, { worldWidth, worldHeight }, IM_COL32(255, 200, 0, 200), false, 2.0f);

	// --- 開始位置・敵の印 ---
	auto marker = [&](const Vector2& foot, ImU32 color, const char* label) {
		worldRect({ foot.x - kMarkerHalfWidth, foot.y }, { foot.x + kMarkerHalfWidth, foot.y + kMarkerHeight }, color, true);
		const Vector2 labelPos = WorldToScreen({ foot.x - kMarkerHalfWidth, foot.y + kMarkerHeight }, camera);
		drawList->AddText({ labelPos.x, labelPos.y - ImGui::GetFontSize() }, IM_COL32(255, 255, 255, 255), label);
	};
	marker(stage.GetPlayerStart(), IM_COL32(60, 220, 90, 140), "START");
	for (const Stage::EnemySpawn& enemy : stage.GetEnemySpawns()) {
		marker(enemy.position, IM_COL32(230, 60, 60, 140), enemy.type.c_str());
	}

	// --- カーソルの下 ---
	if (isCursorInWorld_) {
		if (tool_ == Tool::kBlock) {
			const int x = Stage::ToTile(cursorWorld_.x);
			const int y = Stage::ToTile(cursorWorld_.y);
			worldRect({ x * tile, y * tile }, { (x + 1) * tile, (y + 1) * tile }, IM_COL32(255, 255, 255, 200), false, 2.0f);
		} else {
			const Vector2 foot = PlacementPosition(cursorWorld_);
			worldRect({ foot.x - kMarkerHalfWidth, foot.y }, { foot.x + kMarkerHalfWidth, foot.y + kMarkerHeight }, IM_COL32(255, 255, 255, 200), false, 2.0f);
		}
	}

	drawList->PopClipRect();
}

void StageEditor::DrawPanel(Stage& stage) {
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Stage Editor");
	// 浮いているときは、ゲームの絵をクリックしても「Game」パネルの裏に隠れないよう、いつも手前に出す（フォーカスは奪わない）
	if (!ImGui::IsWindowDocked()) {
		ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
	}
	ImGui::TextUnformatted("F1: back to game (player restarts at START)");
	ImGui::TextUnformatted("L click: place  R click: erase");
	ImGui::TextUnformatted("WASD / middle drag: move  Wheel: zoom");
	ImGui::Separator();

	int tool = static_cast<int>(tool_);
	ImGui::RadioButton("Block", &tool, static_cast<int>(Tool::kBlock));
	ImGui::SameLine();
	ImGui::RadioButton("Enemy", &tool, static_cast<int>(Tool::kEnemy));
	ImGui::SameLine();
	ImGui::RadioButton("Start", &tool, static_cast<int>(Tool::kPlayerStart));
	tool_ = static_cast<Tool>(tool);

	if (tool_ == Tool::kEnemy) {
		// 表にある種類から選ぶ。表にまだ無い名前も下の欄に直接打てる（その敵はゲームでは出ない）
		if (ImGui::BeginCombo("Enemy type", enemyType_)) {
			for (const std::string& type : enemyTypes_) {
				if (ImGui::Selectable(type.c_str(), type == enemyType_)) {
					strcpy_s(enemyType_, type.c_str());
				}
			}
			ImGui::EndCombo();
		}
		ImGui::InputText("Type name", enemyType_, sizeof(enemyType_));
	}
	if (tool_ != Tool::kBlock) {
		ImGui::Checkbox("Snap to tile", &snapToTile_);
	}
	ImGui::Checkbox("Show grid", &showGrid_);

	if (isCursorInWorld_) {
		ImGui::Text("cursor tile = (%d, %d)  world = (%.1f, %.1f)",
			Stage::ToTile(cursorWorld_.x), Stage::ToTile(cursorWorld_.y), cursorWorld_.x, cursorWorld_.y);
	} else {
		ImGui::TextUnformatted("cursor tile = -");
	}
	ImGui::Text("enemies = %d", static_cast<int>(stage.GetEnemySpawns().size()));

	ImGui::Separator();
	if (editWidth_ <= 0 || editHeight_ <= 0) {
		editWidth_ = stage.GetWidth();
		editHeight_ = stage.GetHeight();
	}
	ImGui::Text("size = %d x %d tiles", stage.GetWidth(), stage.GetHeight());
	ImGui::InputInt("Width", &editWidth_);
	ImGui::InputInt("Height", &editHeight_);
	editWidth_ = std::clamp(editWidth_, 1, 2000);
	editHeight_ = std::clamp(editHeight_, 1, 200);
	if (ImGui::Button("Apply size")) {
		stage.Resize(editWidth_, editHeight_);
	}

	// 右端に着いたら移るステージ。空なら右端はただの壁
	char next[256] = {};
	strcpy_s(next, stage.GetNextStage().c_str());
	if (ImGui::InputText("Next stage", next, sizeof(next))) {
		stage.SetNextStage(next);
	}
	ImGui::SetItemTooltip("Stage file to move to when the player reaches the right end. Empty = no exit.");

	ImGui::Separator();
	ImGui::InputText("File", filePath_, sizeof(filePath_));
	if (ImGui::Button("Save")) {
		message_ = stage.Save(filePath_) ? "Saved." : "Save FAILED.";
	}
	ImGui::SameLine();
	if (ImGui::Button("Load")) {
		if (stage.Load(filePath_)) {
			message_ = "Loaded.";
			editWidth_ = stage.GetWidth();
			editHeight_ = stage.GetHeight();
		} else {
			message_ = "Load FAILED (file missing or broken).";
		}
	}
	if (!message_.empty()) {
		ImGui::TextUnformatted(message_.c_str());
	}
	ImGui::End();
}
#endif
