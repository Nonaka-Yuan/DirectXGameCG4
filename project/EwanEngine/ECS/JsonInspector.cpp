#include "JsonInspector.h"

#include <array>
#include <string>

#include "EditorDragDrop.h"
#include "EditorLabels.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;

namespace EwanEngine {

#ifdef USE_IMGUI
	//=============================================================================
	// 内部の道具（値の種類ごとの編集欄）
	//=============================================================================


	namespace {
		// ===== 数の並び（2〜4個）の欄 =====
		/// <summary>2〜4個の数の配列を float の並びとして編集する</summary>
		bool EditFloatArray(const char* label, json& v, int count, bool isColor) {
			std::array<float, 4> f = {};
			for (int i = 0; i < count; ++i) {
				f[i] = (i < static_cast<int>(v.size()) && v[i].is_number()) ? v[i].get<float>() : 0.0f;
			}
			bool changed = false;
			if (isColor && count == 4) {
				changed = ImGui::ColorEdit4(label, f.data());
			} else if (isColor && count == 3) {
				changed = ImGui::ColorEdit3(label, f.data());
			} else if (count == 2) {
				changed = ImGui::DragFloat2(label, f.data(), 0.01f);
			} else if (count == 3) {
				changed = ImGui::DragFloat3(label, f.data(), 0.01f);
			} else {
				changed = ImGui::DragFloat4(label, f.data(), 0.01f);
			}
			if (changed) {
				v = json::array();
				for (int i = 0; i < count; ++i) { v.push_back(f[i]); }
			}
			return changed;
		}

		// ===== 値の見た目から型名を決める =====
		/// <summary>型名が分からないときに JSON の見た目から決める</summary>
		std::string GuessType(const std::string& key, const json& v) {
			if (v.is_boolean()) { return "bool"; }
			if (v.is_number_integer() || v.is_number_unsigned()) { return "int"; }
			if (v.is_number_float()) { return "float"; }
			if (v.is_string()) { return "string"; }
			if (v.is_array() && v.size() >= 2 && v.size() <= 4) {
				for (const json& e : v) {
					if (!e.is_number()) { return ""; }
				}
				// 名前が color / ...Color の 3〜4 個の数は色（MeshRenderer と同じ、色の四角と色を選ぶ窓。Label の shadowColor・Button の hoverColor など）
				const bool colorName = key == "color" || (key.size() > 5 && key.ends_with("Color"));
				if (colorName && v.size() >= 3) { return "color"; }
				return "vec" + std::to_string(v.size());
			}
			return "";
		}

		// ===== 型名ごとの欄を1つ出す =====
		bool EditValue(const char* label, json& v, const std::string& type) {
			if (type == "float") {
				float f = v.is_number() ? v.get<float>() : 0.0f;
				if (ImGui::DragFloat(label, &f, 0.01f)) { v = f; return true; }
			} else if (type == "int") {
				int i = v.is_number() ? v.get<int>() : 0;
				if (ImGui::DragInt(label, &i)) { v = i; return true; }
			} else if (type == "bool") {
				bool b = v.is_boolean() && v.get<bool>();
				if (ImGui::Checkbox(label, &b)) { v = b; return true; }
			} else if (type == "string") {
				std::string s = v.is_string() ? v.get<std::string>() : "";
				std::array<char, 256> buffer = {};
				s.copy(buffer.data(), buffer.size() - 1);
				if (ImGui::InputText(label, buffer.data(), buffer.size())) { v = std::string(buffer.data()); return true; }
				// Assets からモデル・絵・フォント・プレハブを落とせる（欄の名前は問わない。落とした物の参照の文字がそのまま入る）
				if (std::string dropped = s; EditorDragDrop::AcceptAssetInto(dropped)) { v = dropped; return true; }
			} else if (type == "vec2" || type == "vec3" || type == "vec4") {
				return EditFloatArray(label, v, type[3] - '0', false);
			} else if (type == "color") {
				return EditFloatArray(label, v, v.is_array() && v.size() == 3 ? 3 : 4, true);
			} else if (v.is_object()) {
				bool changed = false;
				if (ImGui::TreeNode(label)) {
					changed = InspectJson(v);
					ImGui::TreePop();
				}
				return changed;
			} else {
				// 編集できない形（長い配列など）は見せるだけ
				ImGui::TextDisabled("%s: %s", label, v.dump().c_str());
			}
			return false;
		}
	}
#endif

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== JSON の object を編集欄にする =====
	bool InspectJson(json& value, const json* schema) {
#ifdef USE_IMGUI
		if (!value.is_object()) { return false; }
		bool changed = false;
		for (auto& [key, v] : value.items()) {
			std::string type;
			if (schema && schema->is_object() && schema->contains(key) && (*schema)[key].is_string()) {
				type = (*schema)[key].get<std::string>();
			} else {
				type = GuessType(key, v);
			}
			// 欄の名前は今の部品の表の日本語（無ければキーのまま）。マウスを乗せると説明と JSON のキー
			changed |= EditValue(EditorLabels::Label(key), v, type);
			EditorLabels::Help(key);
		}
		return changed;
#else
		(void)value; (void)schema;
		return false;
#endif
	}
}
