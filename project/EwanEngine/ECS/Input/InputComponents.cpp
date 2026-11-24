#include "InputComponents.h"

#include <array>

#include "ECS/EditorLabels.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector2;

namespace EwanEngine {

	//=============================================================================
	// InputCommand 部品
	//=============================================================================


	// ===== JSON から読む =====
	void InputCommandComponent::Load(const json& j) {
		map = j.value("map", map);
	}

	// ===== JSON に書く =====
	json InputCommandComponent::Save() const {
		return { { "map", map } };
	}

	// ===== Inspector の欄 =====
	void InputCommandComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 割り当てのファイル ---
		std::array<char, 256> buffer = {};
		map.copy(buffer.data(), buffer.size() - 1);
		if (ImGui::InputText(EditorLabels::Label("map"), buffer.data(), buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue)) {
			map = buffer.data();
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

		// --- 操作ごとの状態の表 ---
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

	// ===== 操作を名前で引く =====
	const InputActionState* InputCommandComponent::Find(const std::string& name) const {
		if (!runtime.map) { return nullptr; }
		const int index = runtime.map->FindIndex(name);
		if (index < 0 || index >= static_cast<int>(runtime.actions.size())) { return nullptr; }
		return &runtime.actions[index];
	}

	// ===== 操作を名前で引く（書き換えられる形） =====
	InputActionState* InputCommandComponent::Find(const std::string& name) {
		// const 版を呼んで const を外す（中身を2回書かないため）
		return const_cast<InputActionState*>(static_cast<const InputCommandComponent*>(this)->Find(name));
	}

	// ===== 押しているか =====
	bool InputCommandComponent::Down(const std::string& name) const {
		const InputActionState* s = Find(name);
		return s && s->down;
	}

	// ===== 押した瞬間か =====
	bool InputCommandComponent::Pressed(const std::string& name) const {
		const InputActionState* s = Find(name);
		return s && s->pressed;
	}

	// ===== 2軸の値 =====
	Vector2 InputCommandComponent::Axis(const std::string& name) const {
		const InputActionState* s = Find(name);
		return s ? s->axis : Vector2{ 0.0f, 0.0f };
	}

	// ===== 入力元が押したことを書く =====
	void InputCommandComponent::WriteDown(const std::string& name, bool down) {
		if (InputActionState* s = Find(name)) { s->source.down = s->source.down || down; }
	}

	// ===== 入力元が2軸の値を書く =====
	void InputCommandComponent::WriteAxis(const std::string& name, const Vector2& axis) {
		if (InputActionState* s = Find(name)) { s->source.axis = axis; }
	}

	//=============================================================================
	// PlayerInput 部品
	//=============================================================================


	// ===== JSON から読む =====
	void PlayerInputComponent::Load(const json& j) {
		pad = j.value("pad", pad);
		enabled = j.value("enabled", enabled);
	}

	// ===== JSON に書く =====
	json PlayerInputComponent::Save() const {
		return { { "pad", pad }, { "enabled", enabled } };
	}

	// ===== Inspector の欄 =====
	void PlayerInputComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::DragInt(EditorLabels::Label("pad"), &pad, 0.1f, 0, 3, "%d", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("pad");
		ImGui::Checkbox(EditorLabels::Label("enabled"), &enabled);
		EditorLabels::Help("enabled");
		ImGui::TextDisabled("狙い: %s", runtime.usingMouse ? "マウス" : "スティック・キー");
#endif
	}

	//=============================================================================
	// CommandMove 部品
	//=============================================================================


	// ===== JSON から読む =====
	void CommandMoveComponent::Load(const json& j) {
		action = j.value("action", action);
		speed = j.value("speed", speed);
		cameraRelative = j.value("cameraRelative", cameraRelative);
		faceMove = j.value("faceMove", faceMove);
		enabled = j.value("enabled", enabled);
	}

	// ===== JSON に書く =====
	json CommandMoveComponent::Save() const {
		return { { "action", action }, { "speed", speed }, { "cameraRelative", cameraRelative }, { "faceMove", faceMove }, { "enabled", enabled } };
	}

	// ===== Inspector の欄 =====
	void CommandMoveComponent::Inspect() {
#ifdef USE_IMGUI
		std::array<char, 64> buffer = {};
		action.copy(buffer.data(), buffer.size() - 1);
		if (ImGui::InputText(EditorLabels::Label("action"), buffer.data(), buffer.size())) {
			action = buffer.data();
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
