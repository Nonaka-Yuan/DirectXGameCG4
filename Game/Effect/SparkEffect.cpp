#include "SparkEffect.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

void SparkEffect::Initialize() {
	uint32_t sparkTexture = TextureManager::GetInstance()->Load(kSparkTexture);
	for (auto& spark : sparks_) {
		spark = GPUParticle::Create(sparkTexture, kMaxParticlesPerSpark);
		spark->SetBlendMode(BlendMode::kAdd);
		// 一瞬だけ出すものなので、連続発生はさせない。Spawn のバーストだけで出す
		spark->SetActive(false);
		// 火花は出た瞬間が一番大きくて、すぐ縮む
		spark->SetScalePerFrame(0.88f);
	}

	uint32_t ringTexture = TextureManager::GetInstance()->Load(kRingTexture);
	Primitive::RingDesc desc;
	desc.innerRadius = 0.55f;
	desc.outerRadius = 1.0f;
	desc.segments = 24;
	// 常にカメラを向く。当たった角度によって見え方が変わると、
	// 「当たった」ことが読めるフレームと読めないフレームができてしまう
	desc.mode = Primitive::RingMode::kBillboard2D;

	for (auto& ring : rings_) {
		ring = Primitive::CreateRing(desc, ringTexture);
		ring->SetBlendMode(BlendMode::kAdd);
	}

	// 銃口は火花より小さく短く。被弾と同じ大きさで光ると撃つたびに画面がうるさい
	muzzleSpec_.sparkCount = 10;
	muzzleSpec_.sparkSpeed = 0.22f;
	muzzleSpec_.sparkScale = 0.28f;
	muzzleSpec_.sparkLife = 0.12f;
	muzzleSpec_.ringRadius = 1.1f;
	muzzleSpec_.ringDuration = 0.10f;
	muzzleSpec_.color = { 0.60f, 0.85f, 1.00f };
}

void SparkEffect::Spawn(const Vector3& position, const Vector3& direction, const Spec& spec) {
	// --- 火花 ---
	if (spec.sparkCount > 0 && !sparks_.empty()) {
		GPUParticle& spark = *sparks_[static_cast<size_t>(nextSpark_)];
		nextSpark_ = (nextSpark_ + 1) % static_cast<int>(sparks_.size());

		spark.SetEmitPosition(position);
		spark.SetEmitRadius(0.15f);

		// 当たった向きの逆へ跳ね返す。まっすぐ抜けていくと刺さって見えない
		float length = Length(direction);
		Vector3 back = (length > 0.0001f) ? direction * (-spec.sparkSpeed / length) : Vector3{ 0.0f, 0.0f, 0.0f };
		Vector3 spread = { spec.sparkSpeed, spec.sparkSpeed, spec.sparkSpeed };
		spark.SetVelocityRange(back - spread, back + spread);

		spark.SetLifeTimeRange(spec.sparkLife * 0.5f, spec.sparkLife);
		spark.SetScaleRange(
			{ spec.sparkScale * 0.5f, spec.sparkScale * 0.5f, spec.sparkScale * 0.5f },
			{ spec.sparkScale, spec.sparkScale, spec.sparkScale });
		spark.SetColorRange(spec.color, { 1.0f, 1.0f, 1.0f });
		spark.SetEndColor(spec.color, 0.15f);

		// 頻度の待ちを無視して、このフレームに1回だけ出す
		spark.Emit(static_cast<uint32_t>(spec.sparkCount));
	}

	// --- リング ---
	if (spec.ringRadius > 0.0f && !rings_.empty()) {
		Primitive& ring = *rings_[static_cast<size_t>(nextRing_)];
		nextRing_ = (nextRing_ + 1) % static_cast<int>(rings_.size());

		ring.SetPosition(position);
		ring.SetColor({ spec.color.x, spec.color.y, spec.color.z, 1.0f });
		// 小さく出て、広がりながら消える
		ring.Play(spec.ringDuration, spec.ringRadius * 0.2f, spec.ringRadius, 1.0f, 0.0f);
	}
}

void SparkEffect::Update() {
	for (auto& spark : sparks_) {
		spark->Update();
	}
	for (auto& ring : rings_) {
		ring->Update();
	}
}

void SparkEffect::Draw(const Camera& camera) {
	for (auto& spark : sparks_) {
		spark->Draw(camera);
	}
	// 再生が終わったリングは描かない。アルファ0でも枚数ぶん描画命令が積まれるため
	for (auto& ring : rings_) {
		if (ring->IsPlaying()) {
			ring->Draw(camera);
		}
	}
}

void SparkEffect::DrawImGui() {
#ifdef _DEBUG
	if (!ImGui::CollapsingHeader("Spark")) {
		return;
	}

	auto edit = [](const char* label, Spec& spec) {
		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		ImGui::DragInt("Spark Count", &spec.sparkCount, 0.2f, 0, 128);
		ImGui::DragFloat("Spark Speed", &spec.sparkSpeed, 0.005f, 0.0f, 3.0f);
		ImGui::DragFloat("Spark Scale", &spec.sparkScale, 0.01f, 0.01f, 5.0f);
		ImGui::DragFloat("Spark Life", &spec.sparkLife, 0.005f, 0.01f, 3.0f);
		ImGui::DragFloat("Ring Radius", &spec.ringRadius, 0.05f, 0.0f, 20.0f);
		ImGui::DragFloat("Ring Duration", &spec.ringDuration, 0.005f, 0.01f, 3.0f);
		ImGui::ColorEdit3("Color", &spec.color.x);
		ImGui::PopID();
	};

	edit("Hit", hitSpec_);
	edit("Muzzle", muzzleSpec_);
#endif
}
