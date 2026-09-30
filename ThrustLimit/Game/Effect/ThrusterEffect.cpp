#include "ThrusterEffect.h"
#include "ThrusterTable.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <fstream>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;
using json = nlohmann::json;

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[ThrusterEffect] " + message + "\n").c_str());
	}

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

	// --- JSONの読み書き（キーが無ければ既定値を残す） ---

	void ReadFloat(const json& node, const char* key, float& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_number()) {
			target = found->get<float>();
		}
	}

	void ReadInt(const json& node, const char* key, int& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_number_integer()) {
			target = found->get<int>();
		}
	}

	void ReadBool(const json& node, const char* key, bool& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_boolean()) {
			target = found->get<bool>();
		}
	}

	void ReadString(const json& node, const char* key, std::string& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_string()) {
			target = found->get<std::string>();
		}
	}

	void ReadVector3(const json& node, const char* key, Vector3& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 3) {
			return;
		}
		target.x = (*found)[0].get<float>();
		target.y = (*found)[1].get<float>();
		target.z = (*found)[2].get<float>();
	}

	/// <summary>[min, max] の2要素配列を読みます。</summary>
	void ReadRange(const json& node, const char* key, float& minValue, float& maxValue) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 2) {
			return;
		}
		minValue = (*found)[0].get<float>();
		maxValue = (*found)[1].get<float>();
	}

	json WriteVector3(const Vector3& value) {
		return json::array({ value.x, value.y, value.z });
	}
}

int ThrusterParameters::CountEmitters() const {
	int count = 0;
	for (const ThrusterNozzle& nozzle : nozzles) {
		count += nozzle.mirror ? 2 : 1;
	}
	return count;
}

bool ThrusterParameters::Load(ThrusterParameters& out, const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		// 無くても困らない。コードの既定値のまま動く
		return false;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& error) {
		Warn("failed to parse " + filePath + " : " + error.what());
		return false;
	}

	ReadString(root, "texture", out.texturePath);

	// --- ノズル ---
	auto nozzles = root.find("nozzles");
	if (nozzles != root.end() && nozzles->is_array() && !nozzles->empty()) {
		out.nozzles.clear();
		for (const json& node : *nozzles) {
			if (!node.is_object()) {
				continue;
			}
			ThrusterNozzle nozzle;
			ReadVector3(node, "offset", nozzle.offset);
			ReadBool(node, "mirror", nozzle.mirror);
			ReadFloat(node, "scale", nozzle.scale);
			out.nozzles.push_back(nozzle);
		}
		// 1基も読めなかったら既定値へ戻す。0基だと何も出ずに原因が分かりにくい
		if (out.nozzles.empty()) {
			out.nozzles.push_back(ThrusterNozzle{});
		}
	}

	if (auto jet = root.find("jet"); jet != root.end() && jet->is_object()) {
		ReadVector3(*jet, "direction", out.jetDirection);
		ReadFloat(*jet, "speed", out.jetSpeed);
		ReadFloat(*jet, "spread", out.jetSpread);
		ReadFloat(*jet, "radius", out.emitRadius);
	}

	if (auto emit = root.find("emit"); emit != root.end() && emit->is_object()) {
		ReadInt(*emit, "count", out.emitCount);
		ReadFloat(*emit, "frequency", out.emitFrequency);
		ReadInt(*emit, "stepBurst", out.stepBurstCount);
	}

	if (auto particle = root.find("particle"); particle != root.end() && particle->is_object()) {
		ReadRange(*particle, "lifeTime", out.minLifeTime, out.maxLifeTime);
		ReadRange(*particle, "scale", out.minScale, out.maxScale);
		ReadFloat(*particle, "scalePerFrame", out.scalePerFrame);
	}

	if (auto color = root.find("color"); color != root.end() && color->is_object()) {
		ReadVector3(*color, "startMin", out.startColorMin);
		ReadVector3(*color, "startMax", out.startColorMax);
		ReadVector3(*color, "end", out.endColor);
		ReadFloat(*color, "endRate", out.endColorRate);
	}

	if (auto intensity = root.find("intensity"); intensity != root.end() && intensity->is_object()) {
		ReadFloat(*intensity, "rise", out.intensityRise);
		ReadFloat(*intensity, "boostDash", out.intensityBoostDash);
		ReadFloat(*intensity, "step", out.intensityStep);
		ReadFloat(*intensity, "action", out.intensityAction);
		ReadFloat(*intensity, "ground", out.intensityGround);
		ReadFloat(*intensity, "fall", out.intensityFall);
	}

	// 0や負の値が入ると割り算や確保で壊れるので、ここで最低限だけ守る
	out.emitCount = (std::max)(out.emitCount, 1);
	out.emitFrequency = (std::max)(out.emitFrequency, 0.0001f);
	out.stepBurstCount = (std::max)(out.stepBurstCount, 0);

	return true;
}

bool ThrusterParameters::Save(const ThrusterParameters& parameters, const std::string& filePath) {
	// **今あるファイルを読んでから、知っているキーだけを上書きします。**
	// 白紙から組み立て直すと、JSONに書いた説明（"_comment" など）が保存のたびに消えます。
	// この表は説明が本体のようなものなので、知らないキーはそのまま残します。
	//
	// 並び順は nlohmann がキー名順に整えるので、書いたときの順番は保たれません（中身は残ります）。
	json root;
	{
		std::ifstream existing(filePath);
		if (existing.is_open()) {
			try {
				existing >> root;
			} catch (const json::exception&) {
				// 壊れていたら諦めて白紙から。保存できないより上書きするほうがまし
				root = json::object();
			}
		}
		if (!root.is_object()) {
			root = json::object();
		}
	}

	root["texture"] = parameters.texturePath;

	json nozzles = json::array();
	for (const ThrusterNozzle& nozzle : parameters.nozzles) {
		nozzles.push_back(json{
			{ "offset", WriteVector3(nozzle.offset) },
			{ "mirror", nozzle.mirror },
			{ "scale", nozzle.scale },
		});
	}
	root["nozzles"] = nozzles;

	root["jet"] = json{
		{ "direction", WriteVector3(parameters.jetDirection) },
		{ "speed", parameters.jetSpeed },
		{ "spread", parameters.jetSpread },
		{ "radius", parameters.emitRadius },
	};

	root["emit"] = json{
		{ "count", parameters.emitCount },
		{ "frequency", parameters.emitFrequency },
		{ "stepBurst", parameters.stepBurstCount },
	};

	root["particle"] = json{
		{ "lifeTime", json::array({ parameters.minLifeTime, parameters.maxLifeTime }) },
		{ "scale", json::array({ parameters.minScale, parameters.maxScale }) },
		{ "scalePerFrame", parameters.scalePerFrame },
	};

	root["color"] = json{
		{ "startMin", WriteVector3(parameters.startColorMin) },
		{ "startMax", WriteVector3(parameters.startColorMax) },
		{ "end", WriteVector3(parameters.endColor) },
		{ "endRate", parameters.endColorRate },
	};

	root["intensity"] = json{
		{ "rise", parameters.intensityRise },
		{ "boostDash", parameters.intensityBoostDash },
		{ "step", parameters.intensityStep },
		{ "action", parameters.intensityAction },
		{ "ground", parameters.intensityGround },
		{ "fall", parameters.intensityFall },
	};

	std::ofstream file(filePath);
	if (!file.is_open()) {
		// フォルダが無いと開けない。resources/effects を作ってから保存すること
		Warn("failed to open " + filePath + " for writing");
		return false;
	}
	file << root.dump(2) << std::endl;
	return true;
}

void ThrusterEffect::Initialize(const std::string& modelName) {
	// 設定は機体名で共有。同じ機体が何体いてもJSONは1度しか読まない
	parameters_ = ThrusterTable::Acquire(modelName);
	SyncEmitters();
}

void ThrusterEffect::SyncEmitters() {
	if (!parameters_) {
		return;
	}

	// テクスチャの差し替え。TextureManager がパスでキャッシュしているので読み直しは軽い
	if (loadedTexturePath_ != parameters_->texturePath) {
		textureHandle_ = TextureManager::GetInstance()->Load(parameters_->texturePath);
		loadedTexturePath_ = parameters_->texturePath;
		for (auto& emitter : emitters_) {
			emitter->SetTextureHandle(textureHandle_);
		}
	}

	int required = (std::min)(parameters_->CountEmitters(), kMaxEmitters);
	int current = static_cast<int>(emitters_.size());
	if (required == current) {
		return;
	}

	// 減らすときは末尾から捨てる。増やすときだけ作る
	if (required < current) {
		emitters_.resize(static_cast<size_t>(required));
		return;
	}

	for (int i = current; i < required; ++i) {
		auto emitter = GPUParticle::Create(textureHandle_, kMaxParticlesPerNozzle);
		emitter->SetBlendMode(BlendMode::kAdd);
		// 焚いていないあいだは止めておく。Emit で毎フレーム決め直す
		emitter->SetActive(false);
		emitters_.push_back(std::move(emitter));
	}
}

void ThrusterEffect::Emit(const EmitContext& context) {
	if (!parameters_) {
		return;
	}

	// ImGuiでノズルを増減できるので、毎フレーム設定に追従させる
	SyncEmitters();

	// ボーンが取れないフレームは位置が決まらないので焚かない。
	// 強さを直接渡された場合は状態から引かない（移動層を持たない置物のため）
	float intensity = 0.0f;
	if (context.hasJoint) {
		intensity = (context.intensityOverride >= 0.0f)
			? context.intensityOverride
			: GetIntensity(context);
	}

	size_t index = 0;
	for (const ThrusterNozzle& nozzle : parameters_->nozzles) {
		if (index >= emitters_.size()) {
			break;
		}
		ApplyNozzle(*emitters_[index++], context, nozzle, 1.0f, intensity * nozzle.scale);

		// 左右対称の指定は、Xを反転したもう1基を続けて置く
		if (nozzle.mirror && index < emitters_.size()) {
			ApplyNozzle(*emitters_[index++], context, nozzle, -1.0f, intensity * nozzle.scale);
		}
	}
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
	const ThrusterNozzle& nozzle, float sideSign, float intensity) {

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

	Vector3 offset = nozzle.offset;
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
	for (auto& emitter : emitters_) {
		emitter->Update();
	}
}

void ThrusterEffect::Draw(const Camera& camera) {
	for (auto& emitter : emitters_) {
		emitter->Draw(camera);
	}
}

void ThrusterEffect::Clear() {
	for (auto& emitter : emitters_) {
		emitter->Clear();
	}
}

void ThrusterParameters::DrawImGui() {
#ifdef _DEBUG
	ImGui::SeparatorText("Nozzles");
	ImGui::TextDisabled("%d emitters", CountEmitters());

	for (size_t i = 0; i < nozzles.size(); ++i) {
		ImGui::PushID(static_cast<int>(i));
		ImGui::DragFloat3("Offset", &nozzles[i].offset.x, 0.01f);
		ImGui::Checkbox("Mirror X", &nozzles[i].mirror);
		ImGui::SameLine();
		ImGui::SliderFloat("Scale", &nozzles[i].scale, 0.0f, 2.0f);
		ImGui::PopID();
		ImGui::Separator();
	}

	if (ImGui::Button("Add Nozzle")) {
		nozzles.push_back(nozzles.empty() ? ThrusterNozzle{} : nozzles.back());
	}
	ImGui::SameLine();
	if (ImGui::Button("Remove Nozzle") && nozzles.size() > 1) {
		nozzles.pop_back();
	}

	ImGui::SeparatorText("Jet");
	ImGui::DragFloat3("Direction (local)", &jetDirection.x, 0.01f, -1.0f, 1.0f);
	ImGui::DragFloat("Speed", &jetSpeed, 0.005f, 0.0f, 3.0f);
	ImGui::DragFloat("Spread", &jetSpread, 0.002f, 0.0f, 1.0f);
	ImGui::DragFloat("Radius", &emitRadius, 0.005f, 0.0f, 2.0f);

	ImGui::SeparatorText("Amount");
	ImGui::DragInt("Emit Count", &emitCount, 0.2f, 1, 256);
	ImGui::DragFloat("Emit Frequency", &emitFrequency, 0.001f, 0.0001f, 1.0f, "%.4f");
	ImGui::DragInt("Step Burst", &stepBurstCount, 0.5f, 0, 256);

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
