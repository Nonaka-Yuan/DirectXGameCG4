#include "EnergyOrb.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

void EnergyOrb::Initialize() {
	coreTransform_.Initialize();
	glowTransform_.Initialize();
	haloTransform_.Initialize();
	for (WorldTransform& transform : trailTransforms_) {
		transform.Initialize();
	}
	age_ = 0;
}

void EnergyOrb::Reset(const Vector3& position) {
	age_ = 0;
	lastPosition_ = position;
	history_.fill(position);
}

void EnergyOrb::Place(WorldTransform& transform, const Vector3& position, float radius) {
	transform.scale_ = { radius, radius, radius };
	transform.translation_ = position;
	transform.UpdateMatrix();
	transform.TransferMatrix();
}

void EnergyOrb::Update(const Vector3& position, float radius, const EnergyOrbLook& look) {
	// 前のフレームの位置を覚えて、残像に使う
	for (int i = kHistory - 1; i > 0; --i) {
		history_[i] = history_[i - 1];
	}
	history_[0] = lastPosition_;
	lastPosition_ = position;
	++age_;

	// 出た瞬間は小さく、数フレームでふくらむ。光はゆっくり脈打つ
	const float pop = (look.popFrames > 0) ? (std::min)(1.0f, 0.4f + 0.6f * static_cast<float>(age_) / static_cast<float>(look.popFrames)) : 1.0f;
	const float pulse = 1.0f + look.pulseAmount * std::sin(static_cast<float>(age_) * look.pulseSpeed);
	const float pulseHalo = 1.0f + look.pulseAmount * 1.5f * std::sin(static_cast<float>(age_) * look.pulseSpeed * 0.7f + 1.0f);
	const float r = radius * pop;

	Place(coreTransform_, position, r * look.coreScale);
	Place(glowTransform_, position, r * look.glowScale * pulse);
	Place(haloTransform_, position, r * look.haloScale * pulseHalo);
	for (int i = 0; i < kTrailCount; ++i) {
		// 後ろの残像ほど小さく
		const float shrink = 1.0f - static_cast<float>(i) / static_cast<float>(kTrailCount + 1);
		Place(trailTransforms_[i], history_[(i + 1) * kTrailSpacing - 1], r * look.trailScale * shrink);
	}
}

void EnergyOrb::Draw(const EnergyOrbLook& look, const Camera& camera) {
	// 後ろの残像 → 芯 → 内側の光 → 外側のにじみ の順（加算合成の球は内側から外側へ）
	for (int i = kTrailCount - 1; i >= 0; --i) {
		look.glowModel->Draw(trailTransforms_[i], camera, &look.trailColors[i]);
	}
	look.coreModel->Draw(coreTransform_, camera, look.coreColor);
	look.glowModel->Draw(glowTransform_, camera, look.glowColor);
	look.glowModel->Draw(haloTransform_, camera, look.haloColor);
}

void EnergyOrb::Shared::Initialize(const EnergyOrbPalette& initialPalette) {
	// 芯は光源の影響を受けない明るい球、光は加算合成で重ねる
	coreModel = Model::CreateSphere();
	coreModel->SetLightingMode(Model::LightingMode::kNone);
	glowModel = Model::CreateSphere();
	glowModel->SetLightingMode(Model::LightingMode::kNone);
	glowModel->SetBlendMode(BlendMode::kAdd);
	coreColor.Initialize();
	glowColor.Initialize();
	haloColor.Initialize();
	for (ObjectColor& color : trailColors) {
		color.Initialize();
	}
	look.coreModel = coreModel.get();
	look.glowModel = glowModel.get();
	look.coreColor = &coreColor;
	look.glowColor = &glowColor;
	look.haloColor = &haloColor;
	look.trailColors = trailColors.data();
	palette = initialPalette;
	ApplyColors();
}

void EnergyOrb::Shared::ApplyColors() {
	coreColor.SetColor(palette.core);
	glowColor.SetColor(palette.glow);
	haloColor.SetColor(palette.halo);
	// 残像は後ろほど薄く
	for (int i = 0; i < kTrailCount; ++i) {
		const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(kTrailCount);
		Vector4 color = palette.trail;
		color.w *= fade;
		trailColors[i].SetColor(color);
	}
}

void EnergyOrb::Shared::DrawImGui(const char* label) {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader(label)) {
		ImGui::PushID(label);
		bool changed = false;
		changed |= ImGui::ColorEdit4("Core color", &palette.core.x);
		changed |= ImGui::ColorEdit4("Glow color", &palette.glow.x);
		changed |= ImGui::ColorEdit4("Halo color", &palette.halo.x);
		changed |= ImGui::ColorEdit4("Trail color", &palette.trail.x);
		if (changed) {
			ApplyColors();
		}
		ImGui::DragFloat("Core scale", &look.coreScale, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("Glow scale", &look.glowScale, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("Halo scale", &look.haloScale, 0.01f, 0.0f, 5.0f);
		ImGui::DragFloat("Pulse amount", &look.pulseAmount, 0.005f, 0.0f, 1.0f);
		ImGui::DragFloat("Pulse speed", &look.pulseSpeed, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("Trail scale", &look.trailScale, 0.01f, 0.0f, 3.0f);
		ImGui::DragInt("Pop frames", &look.popFrames, 1, 0, 30);
		ImGui::PopID();
	}
#else
	(void)label;
#endif
}
