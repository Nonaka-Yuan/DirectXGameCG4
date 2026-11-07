#include "InputComponents.h"
#include "ECS/EditorLabels.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector2;

namespace EwanEngine {

	// ---------------- InputCommand ----------------

	void InputCommandComponent::Load(const json& j) {
		map = j.value("map", map);
	}

	json InputCommandComponent::Save() const {
		return { { "map", map } };
	}

	void InputCommandComponent::Inspect() {
#ifdef USE_IMGUI
		char buffer[256] = {};
		map.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText(EditorLabels::Label("map"), buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue)) {
			map = buffer;
		}
		EditorLabels::Help("map");
		ImGui::SameLine();
		if (ImGui::SmallButton("読み直す")) {
			runtime.reloadRequested = true;
		}
		if (!runtime.map) {
			ImGui::TextDisabled("（割り当てを読めていない）");
			return;
		}

		// 1フレームしか立たない判定は目で追えないので、回数で見せる
		if (ImGui::BeginTable("actions", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit)) {
			ImGui::TableSetupColumn("操作");
			ImGui::TableSetupColumn("値");
			ImGui::TableSetupColumn("押した");
			ImGui::TableSetupColumn("2回");
			ImGui::TableSetupColumn("1回");
			ImGui::TableHeadersRow();
			const auto& defs = runtime.map->GetActions();
			for (size_t i = 0; i < defs.size() && i < runtime.actions.size(); ++i) {
				const InputActionState& s = runtime.actions[i];
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); ImGui::TextUnformatted(defs[i].name.c_str());
				ImGui::TableNextColumn();
				if (defs[i].type == InputActionType::Axis2) {
					ImGui::Text("%+.2f %+.2f", s.axis.x, s.axis.y);
				} else {
					ImGui::TextUnformatted(s.down ? "押している" : "-");
				}
				ImGui::TableNextColumn(); ImGui::Text("%d", s.counts.pressed);
				ImGui::TableNextColumn(); ImGui::Text("%d", s.counts.doubleTap);
				ImGui::TableNextColumn(); ImGui::Text("%d", s.counts.singleTap);
			}
			ImGui::EndTable();
		}
#endif
	}

	const InputActionState* InputCommandComponent::Find(const std::string& name) const {
		if (!runtime.map) { return nullptr; }
		const int index = runtime.map->FindIndex(name);
		if (index < 0 || index >= static_cast<int>(runtime.actions.size())) { return nullptr; }
		return &runtime.actions[index];
	}

	InputActionState* InputCommandComponent::Find(const std::string& name) {
		return const_cast<InputActionState*>(static_cast<const InputCommandComponent*>(this)->Find(name));
	}

	bool InputCommandComponent::Down(const std::string& name) const {
		const InputActionState* s = Find(name);
		return s && s->down;
	}

	bool InputCommandComponent::Pressed(const std::string& name) const {
		const InputActionState* s = Find(name);
		return s && s->pressed;
	}

	Vector2 InputCommandComponent::Axis(const std::string& name) const {
		const InputActionState* s = Find(name);
		return s ? s->axis : Vector2{ 0.0f, 0.0f };
	}

	void InputCommandComponent::WriteDown(const std::string& name, bool down) {
		if (InputActionState* s = Find(name)) { s->source.down = s->source.down || down; }
	}

	void InputCommandComponent::WriteAxis(const std::string& name, const Vector2& axis) {
		if (InputActionState* s = Find(name)) { s->source.axis = axis; }
	}

	// ---------------- PlayerInput ----------------

	void PlayerInputComponent::Load(const json& j) {
		pad = j.value("pad", pad);
		enabled = j.value("enabled", enabled);
	}

	json PlayerInputComponent::Save() const {
		return { { "pad", pad }, { "enabled", enabled } };
	}

	void PlayerInputComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::SliderInt(EditorLabels::Label("pad"), &pad, 0, 3);
		EditorLabels::Help("pad");
		ImGui::Checkbox(EditorLabels::Label("enabled"), &enabled);
		EditorLabels::Help("enabled");
#endif
	}

	// ---------------- CommandMove ----------------

	void CommandMoveComponent::Load(const json& j) {
		action = j.value("action", action);
		speed = j.value("speed", speed);
		cameraRelative = j.value("cameraRelative", cameraRelative);
		faceMove = j.value("faceMove", faceMove);
		enabled = j.value("enabled", enabled);
	}

	json CommandMoveComponent::Save() const {
		return { { "action", action }, { "speed", speed }, { "cameraRelative", cameraRelative }, { "faceMove", faceMove }, { "enabled", enabled } };
	}

	void CommandMoveComponent::Inspect() {
#ifdef USE_IMGUI
		char buffer[64] = {};
		action.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText(EditorLabels::Label("action"), buffer, sizeof(buffer))) {
			action = buffer;
		}
		EditorLabels::Help("action");
		ImGui::DragFloat(EditorLabels::Label("speed"), &speed, 0.1f, 0.0f, 200.0f);
		EditorLabels::Help("speed");
		ImGui::Checkbox(EditorLabels::Label("cameraRelative"), &cameraRelative);
		EditorLabels::Help("cameraRelative");
		ImGui::Checkbox(EditorLabels::Label("faceMove"), &faceMove);
		EditorLabels::Help("faceMove");
		ImGui::Checkbox(EditorLabels::Label("enabled"), &enabled);
		EditorLabels::Help("enabled");
#endif
	}
}
