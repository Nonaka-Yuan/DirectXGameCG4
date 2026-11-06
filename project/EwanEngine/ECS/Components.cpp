#include "Components.h"
#include "EditorDragDrop.h"
#include "EditorLabels.h"
#include "Math/JsonConverter.h"
#include <cmath>
#include <numbers>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector3;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>;

		Vector4 ReadVector4(const json& j, const char* key, const Vector4& defaultValue) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 4) { return defaultValue; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>(), a[2].get<float>(), a[3].get<float>() };
		}

		json WriteVector4(const Vector4& v) { return json::array({ v.x, v.y, v.z, v.w }); }

		Vector3 Scaled(const Vector3& v, float s) { return { v.x * s, v.y * s, v.z * s }; }
	}

	// ---------------- Transform ----------------

	Vector3 TransformComponent::GetEulerDegrees() const {
		// 覚えている度の値が今の回転と同じなら、それを返す（同じ回転を表す度は何通りもあるので、打った値を保つ）
		const MyMath::Quaternion fromHint = MyMath::MakeQuaternionFromEuler(Scaled(eulerHintDegrees_, kDegToRad));
		const float dot = fromHint.x * rotation.x + fromHint.y * rotation.y + fromHint.z * rotation.z + fromHint.w * rotation.w;
		if (std::abs(dot) > 0.99999f) { return eulerHintDegrees_; }
		return Scaled(MyMath::MakeEulerFromQuaternion(rotation), kRadToDeg);
	}

	void TransformComponent::SetEulerDegrees(const Vector3& degrees) {
		eulerHintDegrees_ = degrees;
		rotation = MyMath::MakeQuaternionFromEuler(Scaled(degrees, kDegToRad));
	}

	void TransformComponent::Load(const json& j) {
		position = ReadVector3(j, "position", position);
		// JSON は手で書けるよう度のオイラー角（X → Y → Z の順に回す）
		SetEulerDegrees(ReadVector3(j, "rotation", GetEulerDegrees()));
		scale = ReadVector3(j, "scale", scale);
		parent = j.value("parent", parent);
	}

	json TransformComponent::Save() const {
		json j;
		j["position"] = WriteVector3(position);
		j["rotation"] = WriteVector3(GetEulerDegrees());
		j["scale"] = WriteVector3(scale);
		if (!parent.empty()) { j["parent"] = parent; }
		return j;
	}

	void TransformComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::DragFloat3(EditorLabels::Label("position"), &position.x, 0.05f);
		EditorLabels::Help("position");
		Vector3 degrees = GetEulerDegrees();
		if (ImGui::DragFloat3(EditorLabels::Label("rotation"), &degrees.x, 0.5f)) {
			SetEulerDegrees(degrees);
		}
		EditorLabels::Help("rotation");
		ImGui::DragFloat3(EditorLabels::Label("scale"), &scale.x, 0.01f);
		EditorLabels::Help("scale");
		char buffer[128] = {};
		parent.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText(EditorLabels::Label("parent"), buffer, sizeof(buffer))) {
			parent = buffer;
		}
		EditorLabels::Help("parent");
#endif
	}

	Vector3 TransformComponent::GetWorldPosition() const {
		const auto& m = runtime.world.m;
		return { m[3][0], m[3][1], m[3][2] };
	}

	// ---------------- MeshRenderer ----------------

	void MeshRendererComponent::Load(const json& j) {
		model = j.value("model", model);
		color = ReadVector4(j, "color", color);
		blend = j.value("blend", blend);
	}

	json MeshRendererComponent::Save() const {
		return { { "model", model }, { "color", WriteVector4(color) }, { "blend", blend } };
	}

	void MeshRendererComponent::Inspect() {
#ifdef USE_IMGUI
		char buffer[128] = {};
		model.copy(buffer, sizeof(buffer) - 1);
		// 1文字打つたびに読み直さないよう、確定（Enter）したときだけ書き換える
		if (ImGui::InputText(EditorLabels::Label("model"), buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue)) {
			model = buffer;
		}
		EditorLabels::Help("model");
		EditorDragDrop::AcceptAssetInto(model);
		ImGui::ColorEdit4(EditorLabels::Label("color"), &color.x);
		EditorLabels::Help("color");
		static const char* kBlends[] = { "none", "normal", "add", "subtract", "multiply", "screen" };
		if (ImGui::BeginCombo(EditorLabels::Label("blend"), blend.c_str())) {
			for (const char* b : kBlends) {
				if (ImGui::Selectable(b, blend == b)) { blend = b; }
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("blend");
#endif
	}
	// ---------------- Material ----------------

	void MaterialComponent::Load(const json& j) {
		metallic = j.value("metallic", metallic);
		roughness = j.value("roughness", roughness);
		emissive = ReadVector3(j, "emissive", emissive);
		emissiveIntensity = j.value("emissiveIntensity", emissiveIntensity);
	}

	json MaterialComponent::Save() const {
		return {
			{ "metallic", metallic }, { "roughness", roughness },
			{ "emissive", WriteVector3(emissive) }, { "emissiveIntensity", emissiveIntensity },
		};
	}

	void MaterialComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::SliderFloat(EditorLabels::Label("metallic"), &metallic, 0.0f, 1.0f);
		EditorLabels::Help("metallic");
		ImGui::SliderFloat(EditorLabels::Label("roughness"), &roughness, 0.0f, 1.0f);
		EditorLabels::Help("roughness");
		ImGui::ColorEdit3(EditorLabels::Label("emissive"), &emissive.x);
		EditorLabels::Help("emissive");
		ImGui::DragFloat(EditorLabels::Label("emissiveIntensity"), &emissiveIntensity, 0.05f, 0.0f, 100.0f);
		EditorLabels::Help("emissiveIntensity");
#endif
	}

	// ---------------- Animation ----------------
	// 編集欄は書かない（Save の JSON から自動で出る）

	void AnimationComponent::Load(const json& j) {
		clip = j.value("clip", clip);
		speed = j.value("speed", speed);
		loop = j.value("loop", loop);
		fadeSeconds = j.value("fadeSeconds", fadeSeconds);
		upperClip = j.value("upperClip", upperClip);
		upperRoot = j.value("upperRoot", upperRoot);
		upperLoop = j.value("upperLoop", upperLoop);
		upperFadeSeconds = j.value("upperFadeSeconds", upperFadeSeconds);
		// 頼みなので保存しない（C# の PlayAnimation(restart: true)）
		runtime.requestRestart |= j.value("restart", false);
		runtime.requestUpperRestart |= j.value("upperRestart", false);
	}

	json AnimationComponent::Save() const {
		return { { "clip", clip }, { "speed", speed }, { "loop", loop }, { "fadeSeconds", fadeSeconds },
			{ "upperClip", upperClip }, { "upperRoot", upperRoot }, { "upperLoop", upperLoop }, { "upperFadeSeconds", upperFadeSeconds } };
	}

	void AnimationComponent::Inspect() {
#ifdef USE_IMGUI
		auto clipCombo = [&](const char* key, std::string& value, const char* emptyLabel) {
			if (ImGui::BeginCombo(EditorLabels::Label(key), value.empty() ? emptyLabel : value.c_str())) {
				if (ImGui::Selectable(emptyLabel, value.empty())) { value.clear(); }
				for (const std::string& name : runtime.clips) {
					if (ImGui::Selectable(name.c_str(), value == name)) { value = name; }
				}
				ImGui::EndCombo();
			}
			EditorLabels::Help(key);
		};
		clipCombo("clip", clip, "（最初のクリップ）");
		ImGui::DragFloat(EditorLabels::Label("speed"), &speed, 0.01f, 0.0f, 10.0f, "%.2f");
		EditorLabels::Help("speed");
		ImGui::Checkbox(EditorLabels::Label("loop"), &loop);
		EditorLabels::Help("loop");
		ImGui::DragFloat(EditorLabels::Label("fadeSeconds"), &fadeSeconds, 0.01f, 0.0f, 5.0f, "%.2f");
		EditorLabels::Help("fadeSeconds");

		clipCombo("upperClip", upperClip, "（流さない）");
		if (ImGui::BeginCombo(EditorLabels::Label("upperRoot"), upperRoot.c_str())) {
			for (const std::string& name : runtime.joints) {
				if (ImGui::Selectable(name.c_str(), upperRoot == name)) { upperRoot = name; }
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("upperRoot");
		ImGui::Checkbox(EditorLabels::Label("upperLoop"), &upperLoop);
		EditorLabels::Help("upperLoop");
		ImGui::DragFloat(EditorLabels::Label("upperFadeSeconds"), &upperFadeSeconds, 0.01f, 0.0f, 5.0f, "%.2f");
		EditorLabels::Help("upperFadeSeconds");

		// 止めたまま姿勢を見る（保存しない。再生中は流れている時間が優先）
		ImGui::SeparatorText("姿勢を見る");
		if (runtime.played) {
			ImGui::TextDisabled("再生を止めると動かせます");
		} else if (runtime.durationSeconds > 0.0f) {
			ImGui::SliderFloat("時間（秒）", &runtime.previewSeconds, 0.0f, runtime.durationSeconds, "%.3f");
			ImGui::SetItemTooltip("このクリップのこの時間の姿勢を、シーンの中で見る");
			ImGui::Text("%.0f / %.0f フレーム（60 で 1 秒）", runtime.previewSeconds * 60.0f, runtime.durationSeconds * 60.0f);
		} else {
			ImGui::TextDisabled("クリップがありません");
		}
#endif
	}

	void BoneAttachmentComponent::Load(const json& j) {
		joint = j.value("joint", joint);
	}

	json BoneAttachmentComponent::Save() const {
		return { { "joint", joint } };
	}
	// ---------------- Camera ----------------

	void CameraComponent::Load(const json& j) {
		fovDegrees = j.value("fov", fovDegrees);
		nearZ = j.value("near", nearZ);
		farZ = j.value("far", farZ);
		active = j.value("active", active);
	}

	json CameraComponent::Save() const {
		return { { "fov", fovDegrees }, { "near", nearZ }, { "far", farZ }, { "active", active } };
	}

	void CameraComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::DragFloat(EditorLabels::Label("fov"), &fovDegrees, 0.2f, 5.0f, 170.0f);
		EditorLabels::Help("fov");
		ImGui::DragFloat(EditorLabels::Label("near"), &nearZ, 0.01f, 0.01f, 10.0f);
		EditorLabels::Help("near");
		ImGui::DragFloat(EditorLabels::Label("far"), &farZ, 1.0f, 1.0f, 10000.0f);
		EditorLabels::Help("far");
		ImGui::Checkbox(EditorLabels::Label("active"), &active);
		EditorLabels::Help("active");
#endif
	}

	// ---------------- DirectionalLight ----------------

	void DirectionalLightComponent::Load(const json& j) {
		color = ReadVector4(j, "color", color);
		direction = ReadVector3(j, "direction", direction);
		intensity = j.value("intensity", intensity);
		shadows = j.value("shadows", shadows);
		shadowSoftness = j.value("shadowSoftness", shadowSoftness);
	}

	json DirectionalLightComponent::Save() const {
		return {
			{ "color", WriteVector4(color) }, { "direction", WriteVector3(direction) }, { "intensity", intensity },
			{ "shadows", shadows }, { "shadowSoftness", shadowSoftness },
		};
	}

	void DirectionalLightComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::ColorEdit4(EditorLabels::Label("color"), &color.x);
		EditorLabels::Help("color");
		ImGui::DragFloat3(EditorLabels::Label("direction"), &direction.x, 0.01f, -1.0f, 1.0f);
		EditorLabels::Help("direction");
		ImGui::DragFloat(EditorLabels::Label("intensity"), &intensity, 0.01f, 0.0f, 10.0f);
		EditorLabels::Help("intensity");
		ImGui::Checkbox(EditorLabels::Label("shadows"), &shadows);
		EditorLabels::Help("shadows");
		ImGui::DragFloat(EditorLabels::Label("shadowSoftness"), &shadowSoftness, 0.01f, 0.0f, 10.0f);
		EditorLabels::Help("shadowSoftness");
#endif
	}

	// ---------------- PointLight / SpotLight ----------------
	// 編集欄は書かない（Save の JSON から自動で出る）

	void PointLightComponent::Load(const json& j) {
		color = ReadVector3(j, "color", color);
		intensity = j.value("intensity", intensity);
		range = j.value("range", range);
		shadows = j.value("shadows", shadows);
	}

	json PointLightComponent::Save() const {
		return { { "color", WriteVector3(color) }, { "intensity", intensity }, { "range", range }, { "shadows", shadows } };
	}

	void SpotLightComponent::Load(const json& j) {
		color = ReadVector3(j, "color", color);
		intensity = j.value("intensity", intensity);
		range = j.value("range", range);
		angle = j.value("angle", angle);
		innerAngle = j.value("innerAngle", innerAngle);
		shadows = j.value("shadows", shadows);
	}

	json SpotLightComponent::Save() const {
		return {
			{ "color", WriteVector3(color) }, { "intensity", intensity }, { "range", range },
			{ "angle", angle }, { "innerAngle", innerAngle }, { "shadows", shadows },
		};
	}

	// ---------------- AmbientOcclusion ----------------

	void AmbientOcclusionComponent::Load(const json& j) {
		radius = j.value("radius", radius);
		samples = j.value("samples", samples);
		strength = j.value("strength", strength);
	}

	json AmbientOcclusionComponent::Save() const {
		return { { "radius", radius }, { "samples", samples }, { "strength", strength } };
	}

	// ---------------- PostProcess ----------------
	// 編集欄は書かない（Save の JSON から自動で出る）

	void PostProcessComponent::Load(const json& j) {
		const std::string previous = tonemap;
		exposure = j.value("exposure", exposure);
		tonemap = j.value("tonemap", tonemap);
		if (tonemap != previous) { runtime.reported = false; }
		bloom = j.value("bloom", bloom);
		bloomThreshold = j.value("bloomThreshold", bloomThreshold);
		bloomIntensity = j.value("bloomIntensity", bloomIntensity);
		bloomRadius = j.value("bloomRadius", bloomRadius);
	}

	json PostProcessComponent::Save() const {
		return {
			{ "exposure", exposure }, { "tonemap", tonemap }, { "bloom", bloom },
			{ "bloomThreshold", bloomThreshold }, { "bloomIntensity", bloomIntensity }, { "bloomRadius", bloomRadius },
		};
	}
}
