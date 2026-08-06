#include "BattleHud.h"
#include "Game/Character/Character.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr float kScreenWidth = static_cast<float>(WinApp::kWindowWidth);
	constexpr float kScreenHeight = static_cast<float>(WinApp::kWindowHeight);

	const Vector4 kRedLockColor = { 1.0f, 0.25f, 0.25f, 1.0f };
	const Vector4 kGreenLockColor = { 0.35f, 1.0f, 0.5f, 1.0f };
	const Vector4 kSubMarkerColor = { 1.0f, 1.0f, 1.0f, 0.5f };
	const Vector4 kEdgeTargetColor = { 1.0f, 0.25f, 0.25f, 0.9f };
	const Vector4 kEdgeSubColor = { 1.0f, 0.85f, 0.3f, 0.75f };
}

void BattleHud::Bracket::Initialize(uint32_t textureHandle) {
	for (auto& edge : edges) {
		edge = Sprite::Create(textureHandle, { 0.0f, 0.0f });
		edge->SetAnchorPoint({ 0.5f, 0.5f });
	}
}

void BattleHud::Bracket::Update(const Vector2& center, float size, float thickness, const Vector4& color) {
	float half = size * 0.5f;

	// 上・下・左・右の順に辺を並べる
	const Vector2 positions[4] = {
		{ center.x,        center.y - half },
		{ center.x,        center.y + half },
		{ center.x - half, center.y        },
		{ center.x + half, center.y        },
	};
	const Vector2 sizes[4] = {
		{ size,      thickness },
		{ size,      thickness },
		{ thickness, size      },
		{ thickness, size      },
	};

	for (int i = 0; i < 4; ++i) {
		edges[i]->SetPosition(positions[i]);
		edges[i]->SetSize(sizes[i]);
		edges[i]->SetColor(color);
		edges[i]->Update();
	}
}

void BattleHud::Bracket::Draw(uint32_t textureHandle) {
	for (auto& edge : edges) {
		edge->Draw(textureHandle);
	}
}

void BattleHud::Initialize() {
	whiteHandle_ = TextureManager::GetInstance()->Load("resources/white1x1.png");
	edgeMarkerHandle_ = TextureManager::GetInstance()->Load(kEdgeMarkerTexturePath);

	for (int i = 0; i < kMaxMarkers; ++i) {
		brackets_[i].Initialize(whiteHandle_);

		// 四角スプライト。矢印の見た目はテクスチャ側で用意して、ここは回すだけにする
		edgeMarkers_[i] = Sprite::Create(edgeMarkerHandle_, { 0.0f, 0.0f });
		edgeMarkers_[i]->SetAnchorPoint({ 0.5f, 0.5f });
		edgeMarkers_[i]->SetSize({ kEdgeMarkerSize, kEdgeMarkerSize });
	}
}

void BattleHud::Update(const Camera& camera, const LockOnSystem& lockOn) {
	bracketCount_ = 0;
	edgeMarkerCount_ = 0;

	const Character* target = lockOn.GetTarget();
	bool isRedLock = lockOn.IsRedLock();

	for (Character* candidate : lockOn.GetCandidates()) {
		if (!candidate) {
			continue;
		}

		bool isTarget = (candidate == target);
		ScreenPoint point = WorldToScreen(candidate->GetCenterPosition(), camera);

		if (point.isVisible) {
			if (bracketCount_ >= kMaxMarkers) {
				continue;
			}
			// ロック中の相手だけ大きく、赤ロックなら赤に変える
			brackets_[bracketCount_].Update(
				point.position,
				isTarget ? kTargetBracketSize : kSubBracketSize,
				isTarget ? kTargetBracketThickness : kSubBracketThickness,
				isTarget ? (isRedLock ? kRedLockColor : kGreenLockColor) : kSubMarkerColor);
			++bracketCount_;
			continue;
		}

		// --- 画面外 ---
		if (edgeMarkerCount_ >= kMaxMarkers) {
			continue;
		}
		float angle = 0.0f;
		Vector2 edgePosition = ClampToScreenEdge(point.direction, angle);

		Sprite* marker = edgeMarkers_[edgeMarkerCount_].get();
		marker->SetPosition(edgePosition);
		marker->SetRotation(angle);
		marker->SetScale(isTarget ? Vector2{ 1.0f, 1.0f } : Vector2{ 0.7f, 0.7f });
		marker->SetColor(isTarget ? kEdgeTargetColor : kEdgeSubColor);
		marker->Update();
		edgeAngles_[edgeMarkerCount_] = angle;
		++edgeMarkerCount_;
	}
}

void BattleHud::Draw() {
	for (int i = 0; i < bracketCount_; ++i) {
		brackets_[i].Draw(whiteHandle_);
	}
	for (int i = 0; i < edgeMarkerCount_; ++i) {
		edgeMarkers_[i]->Draw(edgeMarkerHandle_);
	}
}

void BattleHud::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("HUD markers: on-screen %d / off-screen %d", bracketCount_, edgeMarkerCount_);
	for (int i = 0; i < edgeMarkerCount_; ++i) {
		ImGui::Text("  edge[%d] angle %.0f deg", i, edgeAngles_[i] * 180.0f / 3.14159265f);
	}
#endif
}

BattleHud::ScreenPoint BattleHud::WorldToScreen(const Vector3& world, const Camera& camera) {
	ScreenPoint result{};

	// --- 方向はビュー空間から作る ---
	// ビュー空間は w 除算が無いので、カメラの真横（クリップ空間の w がほぼ0）にいる相手でも
	// 値が跳ねない。透視投影の座標で向きを出すと、この位置でマーカーが暴れる
	Vector3 viewPosition = TransformVectorByMatrix(world, camera.matView);
	bool isInFront = viewPosition.z > 0.0f;

	// ビューのYは上向き、スクリーンのYは下向きなので反転する
	Vector2 direction = { viewPosition.x, -viewPosition.y };

	if (!isInFront) {
		// 背面の相手は必ず左右の端へ出す。
		// 上下の端に出ると「後ろにいる」ことが読み取れず、振り向く方向も分からない
		float horizontal = std::abs(direction.x);
		float vertical = std::abs(direction.y);
		if (vertical > horizontal) {
			direction.x = (direction.x >= 0.0f ? 1.0f : -1.0f) * vertical;
		}
	}

	float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
	if (length < 0.0001f) {
		// 真後ろ・真上など向きが決まらない場合は下に逃がす
		direction = { 0.0f, 1.0f };
	} else {
		direction.x /= length;
		direction.y /= length;
	}
	result.direction = direction;

	// --- 画面内の位置は通常の透視投影で求める ---
	if (!isInFront) {
		result.position = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };
		result.isVisible = false;
		return result;
	}

	Matrix4x4 viewProjection = Multiply(camera.matView, camera.matProjection);

	float clipX = world.x * viewProjection.m[0][0] + world.y * viewProjection.m[1][0]
		+ world.z * viewProjection.m[2][0] + viewProjection.m[3][0];
	float clipY = world.x * viewProjection.m[0][1] + world.y * viewProjection.m[1][1]
		+ world.z * viewProjection.m[2][1] + viewProjection.m[3][1];
	float clipW = world.x * viewProjection.m[0][3] + world.y * viewProjection.m[1][3]
		+ world.z * viewProjection.m[2][3] + viewProjection.m[3][3];

	if (clipW < 0.0001f) {
		result.position = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };
		result.isVisible = false;
		return result;
	}

	float ndcX = clipX / clipW;
	float ndcY = clipY / clipW;

	result.position = {
		(ndcX * 0.5f + 0.5f) * kScreenWidth,
		(0.5f - ndcY * 0.5f) * kScreenHeight
	};
	result.isVisible = std::abs(ndcX) <= 1.0f && std::abs(ndcY) <= 1.0f;
	return result;
}

Vector2 BattleHud::ClampToScreenEdge(const Vector2& direction, float& outAngle) {
	const Vector2 center = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };

	// 中心から伸ばした半直線が、内側に詰めた矩形のどの辺に当たるかを求める
	float halfWidth = center.x - kEdgeInset;
	float halfHeight = center.y - kEdgeInset;

	float scaleX = (std::abs(direction.x) > 0.0001f) ? halfWidth / std::abs(direction.x) : FLT_MAX;
	float scaleY = (std::abs(direction.y) > 0.0001f) ? halfHeight / std::abs(direction.y) : FLT_MAX;
	float scale = (std::min)(scaleX, scaleY);

	// 三角形は上向き(0,-1)に作られているので、そこからの時計回りの回転量を返す
	outAngle = std::atan2(direction.x, -direction.y);

	return { center.x + direction.x * scale, center.y + direction.y * scale };
}
