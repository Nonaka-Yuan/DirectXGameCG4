#include "ThrusterEffect.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>機体ローカルの向きを、機体の向きでワールドへ回します。</summary>
	/// <remarks>ActionSystem が銃口のオフセットを回すのと同じ式です。</remarks>
	Vector3 RotateByYaw(const Vector3& local, float yaw) {
		float sinYaw = std::sin(yaw);
		float cosYaw = std::cos(yaw);
		return {
			local.x * cosYaw + local.z * sinYaw,
			local.y,
			-local.x * sinYaw + local.z * cosYaw,
		};
	}

	Vector3 SafeNormalize(const Vector3& value, const Vector3& fallback) {
		float length = Length(value);
		return (length > 0.0001f) ? value * (1.0f / length) : fallback;
	}
}

void ThrusterEffect::Initialize(const ThrusterParameters* parameters, uint32_t textureHandle) {
	parameters_ = parameters;

	for (auto& nozzle : nozzles_) {
		nozzle = GPUParticle::Create(textureHandle, kMaxParticlesPerNozzle);
		nozzle->SetBlendMode(BlendMode::kAdd);
		// 焚いていないあいだは止めておく。Emit で毎フレーム決め直します
		nozzle->SetActive(false);
	}
}

void ThrusterEffect::Emit(const EmitContext& context) {
	if (!parameters_ || !nozzles_[0]) {
		return;
	}

	// ボーンが取れないフレームは位置が決まらないので焚かない
	float intensity = context.hasJoint ? GetIntensity(context) : 0.0f;

	// 右(+X)と左(-X)。オフセットのxを反転するだけで左右が揃う
	ApplyNozzle(*nozzles_[0], context, 1.0f, intensity);
	ApplyNozzle(*nozzles_[1], context, -1.0f, intensity);
}

float ThrusterEffect::GetIntensity(const EmitContext& context) const {
	// 技が空中で保持しているあいだ（格闘の突進）は、移動状態に関係なく焚く
	if (context.isActionHovering) {
		return parameters_->intensityAction;
	}

	switch (context.state) {
	case Locomotion::State::Rise:      return parameters_->intensityRise;
	case Locomotion::State::BoostDash: return parameters_->intensityBoostDash;
	case Locomotion::State::Step:      return parameters_->intensityStep;
	case Locomotion::State::Ground:    return parameters_->intensityGround;
	case Locomotion::State::Fall:      return parameters_->intensityFall;
	default:
		// 着地硬直・オーバーヒート・被弾・撃破では焚かない。
		// オーバーヒートは「ブーストが尽きた」状態なので、ここで出すと嘘になる
		return 0.0f;
	}
}

void ThrusterEffect::ApplyNozzle(GPUParticle& particle, const EmitContext& context,
	float sideSign, float intensity) {

	if (intensity <= 0.0f) {
		particle.SetActive(false);
		return;
	}

	// --- 位置 ---
	// ボーンの空間ではなくボーンの「位置」を使い、向きは機体のヨーで回す。
	// 胸のボーンは上半身の追従で捻れるので、その空間で置くとノズルまで一緒に振れてしまう
	Vector3 jointPosition = {
		context.jointWorldMatrix.m[3][0],
		context.jointWorldMatrix.m[3][1],
		context.jointWorldMatrix.m[3][2],
	};

	Vector3 offset = parameters_->nozzleOffset;
	offset.x *= sideSign;
	particle.SetEmitPosition(jointPosition + RotateByYaw(offset, context.facingYaw));
	particle.SetEmitRadius(parameters_->emitRadius);

	// --- 向き ---
	// EmitParticle.CS は min〜max の「箱」の中で初速をランダムに決める。
	// その箱を噴射方向のまわりに置けば、それがそのまま噴射の向きになる
	Vector3 direction = SafeNormalize(parameters_->jetDirection, { 0.0f, 0.0f, -1.0f });
	Vector3 jet = RotateByYaw(direction, context.facingYaw) * (parameters_->jetSpeed * intensity);

	Vector3 spread = { parameters_->jetSpread, parameters_->jetSpread, parameters_->jetSpread };
	particle.SetVelocityRange(jet - spread, jet + spread);

	// --- 量 ---
	int count = (std::max)(1, static_cast<int>(parameters_->emitCount * intensity));
	particle.SetEmitCount(static_cast<uint32_t>(count));
	particle.SetEmitFrequency(parameters_->emitFrequency);

	// --- 粒 ---
	particle.SetLifeTimeRange(parameters_->minLifeTime, parameters_->maxLifeTime);
	particle.SetScaleRange(
		{ parameters_->minScale, parameters_->minScale, parameters_->minScale },
		{ parameters_->maxScale, parameters_->maxScale, parameters_->maxScale });
	particle.SetScalePerFrame(parameters_->scalePerFrame);
	particle.SetColorRange(parameters_->startColorMin, parameters_->startColorMax);
	particle.SetEndColor(parameters_->endColor, parameters_->endColorRate);

	particle.SetActive(true);

	// ステップは踏み出した瞬間だけ強く吹く。踏み出しは1フレームしかないので、
	// 頻度の待ちを無視できるバーストで出す
	if (context.state == Locomotion::State::Step && context.stateFrame == 0) {
		particle.Emit(static_cast<uint32_t>(parameters_->stepBurstCount));
	}
}

void ThrusterEffect::Update() {
	for (auto& nozzle : nozzles_) {
		if (nozzle) {
			nozzle->Update();
		}
	}
}

void ThrusterEffect::Draw(const Camera& camera) {
	for (auto& nozzle : nozzles_) {
		if (nozzle) {
			nozzle->Draw(camera);
		}
	}
}

void ThrusterParameters::DrawImGui() {
#ifdef _DEBUG
	if (!ImGui::CollapsingHeader("Thruster")) {
		return;
	}

	ImGui::SeparatorText("Nozzle");
	ImGui::DragFloat3("Offset from body", &nozzleOffset.x, 0.01f);
	ImGui::TextDisabled("left nozzle mirrors X");
	ImGui::DragFloat("Radius", &emitRadius, 0.005f, 0.0f, 2.0f);

	ImGui::SeparatorText("Jet");
	ImGui::DragFloat3("Direction (local)", &jetDirection.x, 0.01f, -1.0f, 1.0f);
	ImGui::DragFloat("Speed", &jetSpeed, 0.005f, 0.0f, 3.0f);
	ImGui::DragFloat("Spread", &jetSpread, 0.002f, 0.0f, 1.0f);

	ImGui::SeparatorText("Amount");
	ImGui::DragInt("Emit Count", &emitCount, 0.1f, 1, 64);
	ImGui::DragFloat("Emit Frequency", &emitFrequency, 0.001f, 0.001f, 1.0f);
	ImGui::DragInt("Step Burst", &stepBurstCount, 0.5f, 0, 128);

	ImGui::SeparatorText("Particle");
	ImGui::DragFloat("Life Min", &minLifeTime, 0.005f, 0.01f, 5.0f);
	ImGui::DragFloat("Life Max", &maxLifeTime, 0.005f, 0.01f, 5.0f);
	ImGui::DragFloat("Scale Min", &minScale, 0.01f, 0.01f, 10.0f);
	ImGui::DragFloat("Scale Max", &maxScale, 0.01f, 0.01f, 10.0f);
	ImGui::SliderFloat("Scale Per Frame", &scalePerFrame, 0.5f, 1.5f);
	ImGui::TextDisabled("< 1.0 shrinks, > 1.0 spreads");

	ImGui::SeparatorText("Color");
	ImGui::ColorEdit3("Start Min", &startColorMin.x);
	ImGui::ColorEdit3("Start Max", &startColorMax.x);
	ImGui::ColorEdit3("End", &endColor.x);
	ImGui::SliderFloat("End Rate", &endColorRate, 0.0f, 1.0f);

	ImGui::SeparatorText("Intensity By State");
	ImGui::SliderFloat("Rise", &intensityRise, 0.0f, 2.0f);
	ImGui::SliderFloat("Boost Dash", &intensityBoostDash, 0.0f, 2.0f);
	ImGui::SliderFloat("Step", &intensityStep, 0.0f, 2.0f);
	ImGui::SliderFloat("Action (melee rush)", &intensityAction, 0.0f, 2.0f);
	ImGui::SliderFloat("Ground", &intensityGround, 0.0f, 2.0f);
	ImGui::SliderFloat("Fall", &intensityFall, 0.0f, 2.0f);
#endif
}
