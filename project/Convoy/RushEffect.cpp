#include "RushEffect.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	Vector4 WithAlpha(const Vector4& color, float alphaScale) {
		return { color.x, color.y, color.z, color.w * alphaScale };
	}
}

void RushEffect::Initialize() {
	glowModel_ = Model::CreateSphere();
	glowModel_->SetLightingMode(Model::LightingMode::kNone);
	glowModel_->SetBlendMode(BlendMode::kAdd);

	for (WorldTransform& transform : ghostTransforms_) {
		transform.Initialize();
	}
	for (ObjectColor& color : ghostColors_) {
		color.Initialize();
	}
	shieldTransform_.Initialize();
	shieldCoreTransform_.Initialize();
	shieldColor_.Initialize();
	shieldCoreColor_.Initialize();
	for (Line& line : lines_) {
		line.transform.Initialize();
		line.lifeTimer = 0;
	}
	lineColor_.Initialize();
	lineColor_.SetColor(lineColorValue_);
	burstTransform_.Initialize();
	burstColor_.Initialize();
	ghostStrength_ = 0.0f;
	shieldStrength_ = 0.0f;
	burstTimer_ = 0;
	historyCount_ = 0;
}

void RushEffect::Start(const Vector2& center, float facing) {
	// 車の後ろではじける
	burstPosition_ = { center.x - facing * 1.2f, center.y, 0.0f };
	burstTimer_ = burstFrames_;
	historyCount_ = 0;
}

void RushEffect::Place(WorldTransform& transform, const Vector3& position, const Vector3& scale) {
	transform.scale_ = scale;
	transform.translation_ = position;
	transform.UpdateMatrix();
	transform.TransferMatrix();
}

void RushEffect::SpawnLine(const Vector2& center, const Vector2& halfSize, float facing) {
	for (Line& line : lines_) {
		if (line.lifeTimer > 0) {
			continue;
		}
		std::uniform_real_distribution<float> along(-halfSize.x, halfSize.x * 0.5f);
		std::uniform_real_distribution<float> height(-halfSize.y * 0.9f, halfSize.y * 1.2f);
		std::uniform_real_distribution<float> length(0.8f, 1.8f);
		std::uniform_real_distribution<float> depth(-0.6f, 0.6f);
		line.position = { center.x + facing * along(random_), center.y + height(random_), depth(random_) };
		line.length = length(random_);
		line.lifeFrames = lineLifeFrames_;
		line.lifeTimer = lineLifeFrames_;
		return;
	}
}

void RushEffect::Update(bool isRushing, const Vector2& center, const Vector2& halfSize, float facing,
	const WorldTransform& modelTransform) {
	++age_;
	const float fadeStep = 1.0f / static_cast<float>((std::max)(1, fadeOutFrames_));

	// --- 残像: モデルの置き場所を覚えておき、少し前の位置にその姿を描く ---
	for (int i = kHistory - 1; i > 0; --i) {
		historyPosition_[i] = historyPosition_[i - 1];
		historyRotation_[i] = historyRotation_[i - 1];
	}
	historyPosition_[0] = modelTransform.translation_;
	historyRotation_[0] = modelTransform.rotation_;
	modelScale_ = modelTransform.scale_;
	historyCount_ = (std::min)(historyCount_ + 1, kHistory);

	ghostStrength_ = isRushing ? 1.0f : (std::max)(0.0f, ghostStrength_ - fadeStep);
	shieldStrength_ = isRushing ? (std::min)(1.0f, shieldStrength_ + 0.34f) : (std::max)(0.0f, shieldStrength_ - fadeStep * 2.0f);

	for (int i = 0; i < kGhostCount; ++i) {
		const int index = (i + 1) * kGhostSpacing - 1;
		WorldTransform& ghost = ghostTransforms_[i];
		ghost.scale_ = modelScale_;
		ghost.rotation_ = historyRotation_[index];
		ghost.translation_ = historyPosition_[index];
		ghost.UpdateMatrix();
		ghost.TransferMatrix();
		// 後ろの残像ほど薄く。履歴がまだ溜まっていない残像は出さない（手前に重なるので）
		const float back = 1.0f - static_cast<float>(i) / static_cast<float>(kGhostCount);
		const bool hasHistory = historyCount_ > index;
		ghostColors_[i].SetColor(WithAlpha(ghostColorValue_, hasHistory ? back * ghostStrength_ : 0.0f));
	}

	// --- 前の光の盾: 車の前端に、縦長の光の膜。脈打つ ---
	const float pulse = 1.0f + 0.12f * std::sin(static_cast<float>(age_) * 0.8f);
	const Vector3 shieldPosition = { center.x + facing * (halfSize.x + shieldForward_), center.y, 0.0f };
	const float shieldHeight = halfSize.y * shieldHeightScale_ * pulse;
	Place(shieldTransform_, shieldPosition, { 0.45f * pulse, shieldHeight, 1.1f });
	Place(shieldCoreTransform_, shieldPosition, { 0.2f, shieldHeight * 0.7f, 0.7f });
	shieldColor_.SetColor(WithAlpha(shieldColorValue_, shieldStrength_));
	shieldCoreColor_.SetColor(WithAlpha(shieldCoreColorValue_, shieldStrength_));

	// --- 流れる線: 突進中だけ出す。出た場所に残って細く薄れる（車が追い越していく） ---
	if (isRushing && ++lineSpawnTimer_ >= lineSpawnInterval_) {
		lineSpawnTimer_ = 0;
		SpawnLine(center, halfSize, facing);
	}
	for (Line& line : lines_) {
		if (line.lifeTimer <= 0) {
			continue;
		}
		--line.lifeTimer;
		const float life = static_cast<float>(line.lifeTimer) / static_cast<float>(line.lifeFrames);
		Place(line.transform, line.position, { line.length * (0.5f + 0.5f * life), 0.05f * life + 0.01f, 0.05f });
	}

	// --- 出だしの光: ふくらみながら薄れる ---
	if (burstTimer_ > 0) {
		--burstTimer_;
		const float t = 1.0f - static_cast<float>(burstTimer_) / static_cast<float>((std::max)(1, burstFrames_));
		const float scale = 0.4f + (burstMaxScale_ - 0.4f) * t;
		Place(burstTransform_, burstPosition_, { scale, scale, scale * 0.5f });
		burstColor_.SetColor(WithAlpha(burstColorValue_, 1.0f - t));
	}
}

void RushEffect::Draw(Model& playerModel, const Camera& camera) {
	// 残像。プレイヤーのモデルを一時的に加算合成にして、後ろのものから描く
	if (ghostStrength_ > 0.0f) {
		const BlendMode original = playerModel.GetBlendMode();
		playerModel.SetBlendMode(BlendMode::kAdd);
		for (int i = kGhostCount - 1; i >= 0; --i) {
			playerModel.Draw(ghostTransforms_[i], camera, &ghostColors_[i]);
		}
		playerModel.SetBlendMode(original);
	}

	for (Line& line : lines_) {
		if (line.lifeTimer > 0) {
			// 線の濃さは寿命で薄れる分を大きさで出している（色は共通）
			glowModel_->Draw(line.transform, camera, &lineColor_);
		}
	}

	if (burstTimer_ > 0) {
		glowModel_->Draw(burstTransform_, camera, &burstColor_);
	}

	// 盾は内側から外側へ（加算合成の球は外側ほど手前に面がある）
	if (shieldStrength_ > 0.0f) {
		glowModel_->Draw(shieldCoreTransform_, camera, &shieldCoreColor_);
		glowModel_->Draw(shieldTransform_, camera, &shieldColor_);
	}
}

void RushEffect::DrawImGui() {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader("Rush effect")) {
		ImGui::ColorEdit4("Ghost color", &ghostColorValue_.x);
		ImGui::ColorEdit4("Shield color", &shieldColorValue_.x);
		ImGui::ColorEdit4("Shield core color", &shieldCoreColorValue_.x);
		if (ImGui::ColorEdit4("Line color", &lineColorValue_.x)) {
			lineColor_.SetColor(lineColorValue_);
		}
		ImGui::ColorEdit4("Burst color", &burstColorValue_.x);
		ImGui::DragFloat("Shield height scale", &shieldHeightScale_, 0.01f, 0.0f, 5.0f);
		ImGui::DragFloat("Shield forward", &shieldForward_, 0.01f, -2.0f, 2.0f);
		ImGui::DragInt("Line spawn interval", &lineSpawnInterval_, 1, 1, 10);
		ImGui::DragInt("Line life frames", &lineLifeFrames_, 1, 1, 60);
		ImGui::DragInt("Burst frames", &burstFrames_, 1, 1, 60);
		ImGui::DragFloat("Burst max scale", &burstMaxScale_, 0.05f, 0.0f, 10.0f);
		ImGui::DragInt("Fade out frames", &fadeOutFrames_, 1, 1, 60);
	}
#endif
}
