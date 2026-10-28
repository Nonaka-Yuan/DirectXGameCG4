#include "InputComponents.h"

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
		if (ImGui::InputText("Map", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue)) {
			map = buffer;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("Reload")) {
			runtime.reloadRequested = true;
		}
		if (!runtime.map) {
			ImGui::TextDisabled("(map not loaded)");
			return;
		}

		// 1フレームしか立たない判定は目で追えないので、回数で見せる
		if (ImGui::BeginTable("actions", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit)) {
			ImGui::TableSetupColumn("Action");
			ImGui::TableSetupColumn("Value");
			ImGui::TableSetupColumn("Press");
			ImGui::TableSetupColumn("Double");
			ImGui::TableSetupColumn("Single");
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
					ImGui::TextUnformatted(s.down ? "down" : "-");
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
		ImGui::SliderInt("Pad", &pad, 0, 3);
		ImGui::Checkbox("Enabled", &enabled);
#endif
	}

	// ---------------- CommandMove ----------------

	void CommandMoveComponent::Load(const json& j) {
		action = j.value("action", action);
		speed = j.value("speed", speed);
		cameraRelative = j.value("cameraRelative", cameraRelative);
		faceMove = j.value("faceMove", faceMove);
	}

	json CommandMoveComponent::Save() const {
		return { { "action", action }, { "speed", speed }, { "cameraRelative", cameraRelative }, { "faceMove", faceMove } };
	}

	void CommandMoveComponent::Inspect() {
#ifdef USE_IMGUI
		char buffer[64] = {};
		action.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText("Action", buffer, sizeof(buffer))) {
			action = buffer;
		}
		ImGui::DragFloat("Speed (/frame)", &speed, 0.005f, 0.0f, 10.0f);
		ImGui::Checkbox("Camera relative", &cameraRelative);
		ImGui::Checkbox("Face move", &faceMove);
#endif
	}
}
