#include "Components.h"
#include "Math/JsonConverter.h"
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

	void TransformComponent::Load(const json& j) {
		position = ReadVector3(j, "position", position);
		rotation = Scaled(ReadVector3(j, "rotation", Scaled(rotation, kRadToDeg)), kDegToRad);
		scale = ReadVector3(j, "scale", scale);
		parent = j.value("parent", parent);
	}

	json TransformComponent::Save() const {
		json j;
		j["position"] = WriteVector3(position);
		j["rotation"] = WriteVector3(Scaled(rotation, kRadToDeg));
		j["scale"] = WriteVector3(scale);
		if (!parent.empty()) { j["parent"] = parent; }
		return j;
	}

	void TransformComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::DragFloat3("Position", &position.x, 0.05f);
		Vector3 degrees = Scaled(rotation, kRadToDeg);
		if (ImGui::DragFloat3("Rotation (deg)", &degrees.x, 0.5f)) {
			rotation = Scaled(degrees, kDegToRad);
		}
		ImGui::DragFloat3("Scale", &scale.x, 0.01f);
		char buffer[128] = {};
		parent.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText("Parent", buffer, sizeof(buffer))) {
			parent = buffer;
		}
#endif
	}

	Vector3 TransformComponent::GetWorldPosition() const {
		const auto& m = runtime.world.matWorld_.m;
		return { m[3][0], m[3][1], m[3][2] };
	}

	// ---------------- MeshRenderer ----------------

	void MeshRendererComponent::Load(const json& j) {
		model = j.value("model", model);
		color = ReadVector4(j, "color", color);
	}

	json MeshRendererComponent::Save() const {
		return { { "model", model }, { "color", WriteVector4(color) } };
	}

	void MeshRendererComponent::Inspect() {
#ifdef USE_IMGUI
		char buffer[128] = {};
		model.copy(buffer, sizeof(buffer) - 1);
		// 1文字打つたびに読み直さないよう、確定（Enter）したときだけ書き換える
		if (ImGui::InputText("Model", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue)) {
			model = buffer;
		}
		ImGui::SetItemTooltip("engine:cube = engine asset\nName = resources/Name/Name.(glb|obj)\nPress Enter to reload");
		ImGui::ColorEdit4("Color", &color.x);
		if (!runtime.model) {
			ImGui::TextDisabled("(not loaded)");
		}
#endif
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
		ImGui::DragFloat("FOV (deg)", &fovDegrees, 0.2f, 5.0f, 170.0f);
		ImGui::DragFloat("Near", &nearZ, 0.01f, 0.01f, 10.0f);
		ImGui::DragFloat("Far", &farZ, 1.0f, 1.0f, 10000.0f);
		ImGui::Checkbox("Active", &active);
#endif
	}

	// ---------------- DirectionalLight ----------------

	void DirectionalLightComponent::Load(const json& j) {
		color = ReadVector4(j, "color", color);
		direction = ReadVector3(j, "direction", direction);
		intensity = j.value("intensity", intensity);
	}

	json DirectionalLightComponent::Save() const {
		return { { "color", WriteVector4(color) }, { "direction", WriteVector3(direction) }, { "intensity", intensity } };
	}

	void DirectionalLightComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::ColorEdit4("Color", &color.x);
		ImGui::DragFloat3("Direction", &direction.x, 0.01f, -1.0f, 1.0f);
		ImGui::DragFloat("Intensity", &intensity, 0.01f, 0.0f, 10.0f);
#endif
	}
}
