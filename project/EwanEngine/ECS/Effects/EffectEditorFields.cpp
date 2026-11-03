// エフェクトエディタの値の欄（インスペクタ）。値の4つの形（固定・範囲・始め→終わり・カーブ）の欄、
// 点をドラッグするカーブ、色の帯（グラデーション）。JSON を直接書き換える（変えたら EffectEditor が読み直す）
#include "EffectEditor.h"
#ifdef USE_IMGUI
#include "EffectAsset.h"
#include "ECS/EditorDragDrop.h"
#include "externals/imgui/imgui.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using nlohmann::ordered_json;

namespace EwanEngine {

	namespace {
		enum class VType { kFloat, kVec3, kColor };

		/// <summary>名前の欄の幅（値の欄をそろえる）</summary>
		constexpr float kLabelWidth = 130.0f;

		void Help(const char* text) {
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) { ImGui::SetTooltip("%s", text); }
		}

		/// <summary>名前（無いキーは灰色＝既定値）と、値の欄を置く位置へ</summary>
		void Label(const char* label, bool present, const char* help) {
			if (!present) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); }
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			if (!present) { ImGui::PopStyleColor(); }
			if (help) { Help(help); }
			ImGui::SameLine(kLabelWidth);
		}

		/// <summary>書いてあるキーの右に [x]（消すと既定値に戻る）。押したら true</summary>
		bool ResetButton(bool present) {
			if (!present) { return false; }
			ImGui::SameLine();
			const bool pressed = ImGui::SmallButton("x");
			Help("remove this key (use the default value)");
			return pressed;
		}

		// ---- 1つの値（数・[x,y,z]・[r,g,b,a]） ----

		float AsFloat(const ordered_json& j, float fallback = 0.0f) { return j.is_number() ? j.get<float>() : fallback; }

		void AsFloats(const ordered_json& j, float* out, int count, float fallback) {
			for (int i = 0; i < count; ++i) {
				out[i] = j.is_array() && static_cast<int>(j.size()) > i && j[i].is_number() ? j[i].get<float>() : (i == 3 ? 1.0f : fallback);
			}
		}

		ordered_json Floats(const float* v, int count) {
			ordered_json a = ordered_json::array();
			for (int i = 0; i < count; ++i) { a.push_back(v[i]); }
			return a;
		}

		bool ScalarEdit(const char* id, ordered_json& value, VType type, float speed) {
			ImGui::SetNextItemWidth(-40.0f);
			switch (type) {
			case VType::kFloat: {
				float f = AsFloat(value);
				if (ImGui::DragFloat(id, &f, speed, 0.0f, 0.0f, "%.3f")) { value = f; return true; }
				return false;
			}
			case VType::kVec3: {
				float v[3];
				AsFloats(value, v, 3, 0.0f);
				if (ImGui::DragFloat3(id, v, speed, 0.0f, 0.0f, "%.3f")) { value = Floats(v, 3); return true; }
				return false;
			}
			case VType::kColor: {
				float v[4];
				AsFloats(value, v, 4, 1.0f);
				if (ImGui::ColorEdit4(id, v, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaBar)) { value = Floats(v, 4); return true; }
				return false;
			}
			}
			return false;
		}

		// ---- 値の4つの形 ----

		int FormOf(const ordered_json& v) {
			if (v.is_object()) {
				if (v.contains("random")) { return 1; }
				if (v.contains("from")) { return 2; }
				if (v.contains("curve")) { return 3; }
			}
			return 0;
		}

		/// <summary>形を変えるときに引き継ぐ代表の値（固定の値・範囲の小さい方・始め・曲線の最初の点）</summary>
		ordered_json FirstValue(const ordered_json& v) {
			switch (FormOf(v)) {
			case 1: return v["random"].is_array() && !v["random"].empty() ? v["random"][0] : ordered_json(0.0);
			case 2: return FormOf(v["from"]) == 1 ? v["from"]["random"][0] : v["from"];
			case 3: return v["curve"].is_array() && !v["curve"].empty() && v["curve"][0].is_array() ? v["curve"][0][1] : ordered_json(0.0);
			default: return v;
			}
		}

		ordered_json ToForm(const ordered_json& v, int form) {
			const ordered_json a = FirstValue(v);
			switch (form) {
			case 1: return ordered_json{ { "random", ordered_json::array({ a, a }) } };
			case 2: {
				ordered_json j = ordered_json::object();
				j["from"] = a;
				j["to"] = a;
				j["ease"] = "linear";
				return j;
			}
			case 3: return ordered_json{ { "curve", ordered_json::array({ ordered_json::array({ 0.0, a }), ordered_json::array({ 1.0, a }) }) } };
			default: return a;
			}
		}

		/// <summary>点の値（数かベクトル）を c 番目の成分で読む・書く</summary>
		float Component(const ordered_json& value, int c) {
			if (c < 0) { return AsFloat(value); }
			return value.is_array() && static_cast<int>(value.size()) > c && value[c].is_number() ? value[c].get<float>() : 0.0f;
		}
		void SetComponent(ordered_json& value, int c, float f) {
			if (c < 0) { value = f; return; }
			if (!value.is_array()) { value = ordered_json::array({ 0.0, 0.0, 0.0 }); }
			while (static_cast<int>(value.size()) <= c) { value.push_back(0.0); }
			value[c] = f;
		}

		/// <summary>曲線の t での値（点を直線でつなぐ。点は t の小さい順でなくてもよい）</summary>
		ordered_json Interpolate(const ordered_json& keys, float t, int components) {
			std::vector<size_t> order(keys.size());
			for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return AsFloat(keys[a][0]) < AsFloat(keys[b][0]); });
			auto lerp = [&](const ordered_json& a, const ordered_json& b, float u) {
				if (components <= 0) { return ordered_json(AsFloat(a) + (AsFloat(b) - AsFloat(a)) * u); }
				ordered_json out = ordered_json::array();
				for (int c = 0; c < components; ++c) { out.push_back(Component(a, c) + (Component(b, c) - Component(a, c)) * u); }
				return out;
			};
			if (order.empty()) { return components <= 0 ? ordered_json(0.0) : ordered_json::array({ 1.0, 1.0, 1.0, 1.0 }); }
			if (t <= AsFloat(keys[order.front()][0])) { return keys[order.front()][1]; }
			for (size_t i = 1; i < order.size(); ++i) {
				const float t0 = AsFloat(keys[order[i - 1]][0]);
				const float t1 = AsFloat(keys[order[i]][0]);
				if (t <= t1) { return lerp(keys[order[i - 1]][1], keys[order[i]][1], t1 > t0 ? (t - t0) / (t1 - t0) : 1.0f); }
			}
			return keys[order.back()][1];
		}

		void SortKeys(ordered_json& keys, int& selected) {
			if (!keys.is_array()) { return; }
			const ordered_json picked = selected >= 0 && selected < static_cast<int>(keys.size()) ? keys[selected] : ordered_json();
			std::vector<ordered_json> list(keys.begin(), keys.end());
			std::stable_sort(list.begin(), list.end(), [](const ordered_json& a, const ordered_json& b) { return AsFloat(a[0]) < AsFloat(b[0]); });
			keys = ordered_json::array();
			for (size_t i = 0; i < list.size(); ++i) {
				if (!picked.is_null() && list[i] == picked) { selected = static_cast<int>(i); }
				keys.push_back(list[i]);
			}
		}

		/// <summary>
		/// 曲線のグラフ。横が寿命（0〜1）、縦が値。点をドラッグで動かす・ダブルクリックで足す・右クリックで消す。
		/// components が 3 ならベクトル（edit の成分だけ動かす。3本とも描く）
		/// </summary>
		bool CurveGraph(ordered_json& keys, int components, int edit) {
			bool changed = false;
			ImGuiStorage* storage = ImGui::GetStateStorage();
			const ImGuiID dragId = ImGui::GetID("drag");
			const ImGuiID selectedId = ImGui::GetID("selected");
			const ImGuiID minId = ImGui::GetID("min");
			const ImGuiID maxId = ImGui::GetID("max");
			int drag = storage->GetInt(dragId, -1);
			int selected = storage->GetInt(selectedId, 0);

			// 縦の範囲: 点の値の最小〜最大（ドラッグ中は始めた時の範囲のまま。動かすたびに目盛りが変わらないように）
			float lo = 0.0f;
			float hi = 1.0f;
			if (drag >= 0) {
				lo = storage->GetFloat(minId, 0.0f);
				hi = storage->GetFloat(maxId, 1.0f);
			} else {
				bool first = true;
				for (const ordered_json& k : keys) {
					for (int c = (components > 0 ? 0 : -1); c < (components > 0 ? components : 0); ++c) {
						const float v = Component(k[1], c);
						lo = first ? v : (std::min)(lo, v);
						hi = first ? v : (std::max)(hi, v);
						first = false;
					}
				}
				lo = (std::min)(lo, 0.0f);
				if (hi - lo < 1e-3f) { hi = lo + 1.0f; }
				const float pad = (hi - lo) * 0.15f;
				lo -= lo < 0.0f ? pad : 0.0f;
				hi += pad;
			}

			const float width = (std::max)(ImGui::GetContentRegionAvail().x - 8.0f, 120.0f);
			const float height = 110.0f;
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			const ImVec2 p1 = ImVec2(p0.x + width, p0.y + height);
			auto toScreen = [&](float t, float v) { return ImVec2(p0.x + t * width, p1.y - (v - lo) / (hi - lo) * height); };
			ImDrawList* draw = ImGui::GetWindowDrawList();
			draw->AddRectFilled(p0, p1, IM_COL32(28, 28, 32, 255));
			for (int i = 1; i < 4; ++i) {
				const float x = p0.x + width * static_cast<float>(i) / 4.0f;
				draw->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), IM_COL32(55, 55, 60, 255));
			}
			if (lo < 0.0f && hi > 0.0f) { draw->AddLine(toScreen(0.0f, 0.0f), toScreen(1.0f, 0.0f), IM_COL32(90, 90, 95, 255)); }
			char text[32];
			snprintf(text, sizeof(text), "%.2f", hi);
			draw->AddText(ImVec2(p0.x + 3.0f, p0.y + 1.0f), IM_COL32(140, 140, 140, 255), text);
			snprintf(text, sizeof(text), "%.2f", lo);
			draw->AddText(ImVec2(p0.x + 3.0f, p1.y - 15.0f), IM_COL32(140, 140, 140, 255), text);

			// 線（t の順につなぐ）。ベクトルは X 赤・Y 緑・Z 青、動かす成分を濃く
			std::vector<size_t> order(keys.size());
			for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return AsFloat(keys[a][0]) < AsFloat(keys[b][0]); });
			const ImU32 lineColors[3] = { IM_COL32(230, 90, 90, 255), IM_COL32(110, 210, 110, 255), IM_COL32(100, 140, 240, 255) };
			for (int c = (components > 0 ? 0 : -1); c < (components > 0 ? components : 0); ++c) {
				const ImU32 color = c < 0 ? IM_COL32(230, 230, 230, 255) : (c == edit ? lineColors[c] : (lineColors[c] & 0x00FFFFFF) | 0x70000000);
				ImVec2 prev = toScreen(0.0f, order.empty() ? 0.0f : Component(keys[order.front()][1], c));
				for (size_t i : order) {
					const ImVec2 p = toScreen(AsFloat(keys[i][0]), Component(keys[i][1], c));
					draw->AddLine(prev, p, color, 2.0f);
					prev = p;
				}
				draw->AddLine(prev, toScreen(1.0f, order.empty() ? 0.0f : Component(keys[order.back()][1], c)), color, 2.0f);
			}
			// 点
			const int c = components > 0 ? edit : -1;
			for (size_t i = 0; i < keys.size(); ++i) {
				const ImVec2 p = toScreen(AsFloat(keys[i][0]), Component(keys[i][1], c));
				draw->AddCircleFilled(p, static_cast<int>(i) == selected ? 5.0f : 4.0f, static_cast<int>(i) == selected ? IM_COL32(255, 200, 80, 255) : IM_COL32(220, 220, 220, 255));
			}

			ImGui::InvisibleButton("##graph", ImVec2(width, height), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			auto nearest = [&]() {
				int best = -1;
				float bestDistance = 8.0f * 8.0f;
				for (size_t i = 0; i < keys.size(); ++i) {
					const ImVec2 p = toScreen(AsFloat(keys[i][0]), Component(keys[i][1], c));
					const float d = (p.x - mouse.x) * (p.x - mouse.x) + (p.y - mouse.y) * (p.y - mouse.y);
					if (d < bestDistance) { bestDistance = d; best = static_cast<int>(i); }
				}
				return best;
			};
			const float mouseT = (std::clamp)((mouse.x - p0.x) / width, 0.0f, 1.0f);
			const float mouseV = lo + (p1.y - mouse.y) / height * (hi - lo);
			if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				drag = nearest();
				if (drag >= 0) { selected = drag; storage->SetFloat(minId, lo); storage->SetFloat(maxId, hi); }
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && nearest() < 0) {
				// 足す: その t の今の値で（形が変わらないように）
				ordered_json value = Interpolate(keys, mouseT, components);
				if (components <= 0) { value = mouseV; } else { SetComponent(value, edit, mouseV); }
				keys.push_back(ordered_json::array({ mouseT, value }));
				selected = static_cast<int>(keys.size()) - 1;
				SortKeys(keys, selected);
				drag = -1;
				changed = true;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
				const int hit = nearest();
				if (hit >= 0 && keys.size() > 1) {
					keys.erase(keys.begin() + hit);
					selected = 0;
					drag = -1;
					changed = true;
				}
			}
			if (drag >= 0 && drag < static_cast<int>(keys.size()) && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				keys[drag][0] = mouseT;
				SetComponent(keys[drag][1], c, mouseV);
				changed = true;
			}
			if (ImGui::IsItemDeactivated() && drag >= 0) {
				selected = drag;
				SortKeys(keys, selected);
				drag = -1;
				changed = true;
			}
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("drag a point / double-click: add / right-click: delete"); }
			storage->SetInt(dragId, drag);
			storage->SetInt(selectedId, selected);

			// 選んだ点を数で
			if (selected >= 0 && selected < static_cast<int>(keys.size())) {
				ImGui::SetNextItemWidth(70.0f);
				float t = AsFloat(keys[selected][0]);
				if (ImGui::DragFloat("##t", &t, 0.005f, 0.0f, 1.0f, "t %.3f")) { keys[selected][0] = (std::clamp)(t, 0.0f, 1.0f); changed = true; }
				ImGui::SameLine();
				changed |= ScalarEdit("##pointValue", keys[selected][1], components > 0 ? VType::kVec3 : VType::kFloat, 0.01f);
			}
			return changed;
		}

		ImU32 ToColor(const ordered_json& v, bool withAlpha) {
			float c[4];
			AsFloats(v, c, 4, 1.0f);
			auto u8 = [](float f) { return static_cast<int>((std::clamp)(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
			return IM_COL32(u8(c[0]), u8(c[1]), u8(c[2]), withAlpha ? u8(c[3]) : 255);
		}

		/// <summary>色の曲線: 横の帯（上は色、下の細い所は不透明度）と、下の印。印をドラッグ・帯をダブルクリックで足す・印を右クリックで消す</summary>
		bool GradientEditor(ordered_json& keys) {
			bool changed = false;
			ImGuiStorage* storage = ImGui::GetStateStorage();
			const ImGuiID dragId = ImGui::GetID("drag");
			const ImGuiID selectedId = ImGui::GetID("selected");
			int drag = storage->GetInt(dragId, -1);
			int selected = storage->GetInt(selectedId, 0);

			const float width = (std::max)(ImGui::GetContentRegionAvail().x - 8.0f, 120.0f);
			const float barHeight = 22.0f;
			const float alphaHeight = 6.0f;
			const float markerHeight = 12.0f;
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			ImDrawList* draw = ImGui::GetWindowDrawList();

			std::vector<size_t> order(keys.size());
			for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return AsFloat(keys[a][0]) < AsFloat(keys[b][0]); });
			auto xOf = [&](float t) { return p0.x + (std::clamp)(t, 0.0f, 1.0f) * width; };
			auto alphaGray = [](const ordered_json& v) {
				float c[4];
				AsFloats(v, c, 4, 1.0f);
				const int g = static_cast<int>((std::clamp)(c[3], 0.0f, 1.0f) * 255.0f);
				return IM_COL32(g, g, g, 255);
			};
			if (!order.empty()) {
				float prevX = p0.x;
				const ordered_json* prev = &keys[order.front()][1];
				for (size_t i : order) {
					const float x = xOf(AsFloat(keys[i][0]));
					const ordered_json& v = keys[i][1];
					draw->AddRectFilledMultiColor(ImVec2(prevX, p0.y), ImVec2(x, p0.y + barHeight), ToColor(*prev, false), ToColor(v, false), ToColor(v, false), ToColor(*prev, false));
					draw->AddRectFilledMultiColor(ImVec2(prevX, p0.y + barHeight), ImVec2(x, p0.y + barHeight + alphaHeight), alphaGray(*prev), alphaGray(v), alphaGray(v), alphaGray(*prev));
					prevX = x;
					prev = &v;
				}
				draw->AddRectFilled(ImVec2(prevX, p0.y), ImVec2(p0.x + width, p0.y + barHeight), ToColor(*prev, false));
				draw->AddRectFilled(ImVec2(prevX, p0.y + barHeight), ImVec2(p0.x + width, p0.y + barHeight + alphaHeight), alphaGray(*prev));
			}
			draw->AddRect(p0, ImVec2(p0.x + width, p0.y + barHeight + alphaHeight), IM_COL32(90, 90, 90, 255));
			const float markerTop = p0.y + barHeight + alphaHeight + 1.0f;
			for (size_t i = 0; i < keys.size(); ++i) {
				const float x = xOf(AsFloat(keys[i][0]));
				const bool isSelected = static_cast<int>(i) == selected;
				draw->AddTriangleFilled(ImVec2(x, markerTop), ImVec2(x - 6.0f, markerTop + markerHeight), ImVec2(x + 6.0f, markerTop + markerHeight), ToColor(keys[i][1], false));
				draw->AddTriangle(ImVec2(x, markerTop), ImVec2(x - 6.0f, markerTop + markerHeight), ImVec2(x + 6.0f, markerTop + markerHeight),
					isSelected ? IM_COL32(255, 200, 80, 255) : IM_COL32(200, 200, 200, 255), isSelected ? 2.0f : 1.0f);
			}

			ImGui::InvisibleButton("##gradient", ImVec2(width, barHeight + alphaHeight + markerHeight + 2.0f), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			const float mouseT = (std::clamp)((mouse.x - p0.x) / width, 0.0f, 1.0f);
			auto nearest = [&]() {
				int best = -1;
				float bestDistance = 7.0f;
				for (size_t i = 0; i < keys.size(); ++i) {
					const float d = std::abs(xOf(AsFloat(keys[i][0])) - mouse.x);
					if (d < bestDistance) { bestDistance = d; best = static_cast<int>(i); }
				}
				return best;
			};
			if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				drag = nearest();
				if (drag >= 0) { selected = drag; }
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && nearest() < 0) {
				keys.push_back(ordered_json::array({ mouseT, Interpolate(keys, mouseT, 4) }));
				selected = static_cast<int>(keys.size()) - 1;
				SortKeys(keys, selected);
				drag = -1;
				changed = true;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
				const int hit = nearest();
				if (hit >= 0 && keys.size() > 1) { keys.erase(keys.begin() + hit); selected = 0; drag = -1; changed = true; }
			}
			if (drag >= 0 && drag < static_cast<int>(keys.size()) && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)
				&& ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
				keys[drag][0] = mouseT;
				changed = true;
			}
			if (ImGui::IsItemDeactivated() && drag >= 0) {
				selected = drag;
				SortKeys(keys, selected);
				drag = -1;
				changed = true;
			}
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("drag a marker / double-click the bar: add / right-click a marker: delete\nlower strip = opacity (white = opaque)"); }
			storage->SetInt(dragId, drag);
			storage->SetInt(selectedId, selected);

			if (selected >= 0 && selected < static_cast<int>(keys.size())) {
				ImGui::SetNextItemWidth(70.0f);
				float t = AsFloat(keys[selected][0]);
				if (ImGui::DragFloat("##t", &t, 0.005f, 0.0f, 1.0f, "t %.3f")) { keys[selected][0] = (std::clamp)(t, 0.0f, 1.0f); changed = true; }
				ImGui::SameLine();
				changed |= ScalarEdit("##pointColor", keys[selected][1], VType::kColor, 0.01f);
			}
			return changed;
		}

		/// <summary>
		/// 値の4つの形の欄。node[key] を書き換える（無ければ def を見せ、触ったら書く）。onlyConstant なら固定と範囲だけ（寿命）
		/// </summary>
		bool ValueField(const char* label, ordered_json& owner, const char* key, const ordered_json& def, VType type, float speed,
			const char* help, bool onlyConstant = false) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			ordered_json value = present ? owner[key] : def;
			int form = FormOf(value);
			Label(label, present, help);
			const char* forms[] = { "value", "random", "from -> to", "curve" };
			ImGui::SetNextItemWidth(100.0f);
			if (ImGui::Combo("##form", &form, forms, onlyConstant ? 2 : 4)) { value = ToForm(value, form); }
			Help("value: one number / random: picked once when a particle is born\nfrom -> to: start to end of the particle's life / curve: points over its life");
			bool reset = ResetButton(present);

			ImGui::Indent(16.0f);
			switch (FormOf(value)) {
			case 0:
				ScalarEdit("##v", value, type, speed);
				break;
			case 1:
				ScalarEdit("min##r", value["random"][0], type, speed);
				ScalarEdit("max##r", value["random"][1], type, speed);
				break;
			case 2:
				for (const char* side : { "from", "to" }) {
					ImGui::PushID(side);
					bool random = FormOf(value[side]) == 1;
					if (ImGui::Checkbox("rand", &random)) {
						value[side] = random ? ordered_json{ { "random", ordered_json::array({ value[side], value[side] }) } } : FirstValue(value[side]);
					}
					Help("pick this end at random between two values");
					ImGui::SameLine();
					ImGui::TextUnformatted(side);
					ImGui::SameLine(110.0f);
					if (FormOf(value[side]) == 1) {
						ImGui::BeginGroup();
						ScalarEdit("##a", value[side]["random"][0], type, speed);
						ScalarEdit("##b", value[side]["random"][1], type, speed);
						ImGui::EndGroup();
					} else {
						ScalarEdit("##v", value[side], type, speed);
					}
					ImGui::PopID();
				}
				{
					const char* eases[] = { "linear", "in", "out", "inOut" };
					int ease = 0;
					const std::string current = value.value("ease", std::string("linear"));
					for (int i = 0; i < 4; ++i) { if (current == eases[i]) { ease = i; } }
					ImGui::SetNextItemWidth(100.0f);
					if (ImGui::Combo("ease", &ease, eases, 4)) { value["ease"] = eases[ease]; }
					Help("in: slow start / out: slow end (fast then settles) / inOut: slow at both ends");
				}
				break;
			case 3: {
				ordered_json& keys = value["curve"];
				if (!keys.is_array() || keys.empty()) { keys = ordered_json::array({ ordered_json::array({ 0.0, FirstValue(value) }) }); }
				if (type == VType::kColor) {
					GradientEditor(keys);
				} else if (type == VType::kVec3) {
					ImGuiStorage* storage = ImGui::GetStateStorage();
					const ImGuiID componentId = ImGui::GetID("component");
					int component = storage->GetInt(componentId, 0);
					ImGui::RadioButton("x", &component, 0);
					ImGui::SameLine();
					ImGui::RadioButton("y", &component, 1);
					ImGui::SameLine();
					ImGui::RadioButton("z", &component, 2);
					storage->SetInt(componentId, component);
					CurveGraph(keys, 3, component);
				} else {
					CurveGraph(keys, 0, 0);
				}
				break;
			}
			}
			ImGui::Unindent(16.0f);
			ImGui::PopID();

			if (reset) { owner.erase(key); return true; }
			if (present ? owner[key] != value : value != def) { owner[key] = value; return true; }
			return false;
		}

		// ---- ふつうの欄（無ければ既定値を見せ、触ったら書く） ----

		bool NumberField(const char* label, ordered_json& owner, const char* key, float def, float speed, const char* help, float lo = 0.0f, float hi = 0.0f) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			float v = present ? AsFloat(owner[key], def) : def;
			Label(label, present, help);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::DragFloat("##v", &v, speed, lo, hi, "%.3f");
			if (changed) { owner[key] = v; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		bool IntField(const char* label, ordered_json& owner, const char* key, int def, const char* help, int lo, int hi) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			int v = present && owner[key].is_number() ? owner[key].get<int>() : def;
			Label(label, present, help);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::DragInt("##v", &v, 0.2f, lo, hi);
			if (changed) { owner[key] = (std::clamp)(v, lo, hi); }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		bool BoolField(const char* label, ordered_json& owner, const char* key, bool def, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			bool v = present && owner[key].is_boolean() ? owner[key].get<bool>() : def;
			Label(label, present, help);
			bool changed = ImGui::Checkbox("##v", &v);
			if (changed) { owner[key] = v; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		bool EnumField(const char* label, ordered_json& owner, const char* key, const std::vector<const char*>& options, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			const std::string current = present && owner[key].is_string() ? owner[key].get<std::string>() : options.front();
			int index = 0;
			for (size_t i = 0; i < options.size(); ++i) { if (current == options[i]) { index = static_cast<int>(i); } }
			Label(label, present, help);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::Combo("##v", &index, options.data(), static_cast<int>(options.size()));
			if (changed) { owner[key] = options[index]; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		bool VectorField(const char* label, ordered_json& owner, const char* key, std::initializer_list<float> def, float speed, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			const int count = static_cast<int>(def.size());
			float v[3] = {};
			std::copy(def.begin(), def.end(), v);
			if (present) { AsFloats(owner[key], v, count, 0.0f); }
			Label(label, present, help);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = count == 2 ? ImGui::DragFloat2("##v", v, speed, 0.0f, 0.0f, "%.3f") : ImGui::DragFloat3("##v", v, speed, 0.0f, 0.0f, "%.3f");
			if (changed) { owner[key] = Floats(v, count); }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		bool ColorField(const char* label, ordered_json& owner, const char* key, std::initializer_list<float> def, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			float v[3] = {};
			std::copy(def.begin(), def.end(), v);
			if (present) { AsFloats(owner[key], v, 3, 0.0f); }
			Label(label, present, help);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::ColorEdit3("##v", v, ImGuiColorEditFlags_Float);
			if (changed) { owner[key] = Floats(v, 3); }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		/// <summary>文字の欄。Assets パネルから絵・モデルを落とせる</summary>
		bool StringField(const char* label, ordered_json& owner, const char* key, const char* help, const char* hint) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			std::string v = present && owner[key].is_string() ? owner[key].get<std::string>() : std::string();
			char buffer[260];
			strncpy_s(buffer, v.c_str(), _TRUNCATE);
			Label(label, present, help);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = false;
			if (ImGui::InputTextWithHint("##v", hint, buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue)) { v = buffer; changed = true; }
			if (ImGui::IsItemDeactivatedAfterEdit()) { v = buffer; changed = true; }
			if (EditorDragDrop::AcceptAssetInto(v)) { changed = true; }
			if (changed) { owner[key] = v; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		/// <summary>
		/// 時間の欄（"lifeFrames" か "lifeSeconds"）。単位を選べ、変えると値を直してキーも書き換える。
		/// valueForms なら固定と範囲（寿命）、そうでなければ数だけ
		/// </summary>
		bool TimeField(const char* label, ordered_json& owner, const char* base, float defFrames, const char* help, bool valueForms) {
			ImGui::PushID(base);
			const std::string framesKey = std::string(base) + "Frames";
			const std::string secondsKey = std::string(base) + "Seconds";
			bool seconds = owner.contains(secondsKey) && !owner.contains(framesKey);
			bool changed = false;
			const std::string& key = seconds ? secondsKey : framesKey;
			const ordered_json def = seconds ? ordered_json(defFrames / 60.0f) : ordered_json(defFrames);
			if (valueForms) {
				changed = ValueField(label, owner, key.c_str(), def, VType::kFloat, seconds ? 0.01f : 0.5f, help, true);
			} else {
				changed = NumberField(label, owner, key.c_str(), def.get<float>(), seconds ? 0.01f : 0.5f, help, 0.0f, 100000.0f);
			}
			// 単位: 変えると値を直す（60 フレーム = 1 秒）
			ImGui::Indent(16.0f);
			int unit = seconds ? 1 : 0;
			const char* units[] = { "frames", "seconds" };
			ImGui::SetNextItemWidth(100.0f);
			if (ImGui::Combo("unit", &unit, units, 2) && (unit == 1) != seconds) {
				const std::string from = seconds ? secondsKey : framesKey;
				const std::string to = seconds ? framesKey : secondsKey;
				const float scale = seconds ? 60.0f : 1.0f / 60.0f;
				if (owner.contains(from)) {
					std::function<void(ordered_json&)> rescale = [&](ordered_json& j) {
						if (j.is_number()) { j = j.get<float>() * scale; }
						else if (j.is_array() || j.is_object()) { for (auto& e : j) { rescale(e); } }
					};
					ordered_json v = owner[from];
					rescale(v);
					owner.erase(from);
					owner[to] = v;
				} else {
					owner[to] = defFrames * (unit == 1 ? 1.0f / 60.0f : 1.0f);
				}
				changed = true;
			}
			Help("frames: 60 = 1 second (good for fighting-game timing) / seconds");
			ImGui::Unindent(16.0f);
			ImGui::PopID();
			return changed;
		}

		/// <summary>部分のオブジェクト（spawn・shape・renderer・flipbook）を写しで編集し、変わったら戻す（空になったら消す）</summary>
		template <class Fn>
		void SubObject(ordered_json& owner, const char* key, Fn&& fn) {
			ordered_json sub = owner.contains(key) && owner[key].is_object() ? owner[key] : ordered_json::object();
			ImGui::PushID(key);
			if (fn(sub)) {
				if (sub.empty()) { owner.erase(key); } else { owner[key] = sub; }
			}
			ImGui::PopID();
		}
	}

	void EffectEditor::DrawInspector() {
		ordered_json* node = FindNode(selected_);
		if (!node) {
			DrawEffectSettings();
			return;
		}
		DrawNodeFields(*node);
	}

	void EffectEditor::DrawEffectSettings() {
		ImGui::SeparatorText("Effect");
		ImGui::TextDisabled("%s", path_.c_str());
		EnumField("time", doc_, "time", { "game", "ignoreHitStop", "unscaled" },
			"game: slow motion and hit stop apply (default)\nignoreHitStop: keeps moving during hit stop (slow motion still applies)\nunscaled: neither applies");
		std::string description = doc_.value("description", std::string());
		char buffer[1024];
		strncpy_s(buffer, description.c_str(), _TRUNCATE);
		ImGui::TextUnformatted("description");
		ImGui::InputTextMultiline("##description", buffer, sizeof(buffer), ImVec2(-1.0f, 80.0f));
		if (ImGui::IsItemDeactivatedAfterEdit()) { doc_["description"] = std::string(buffer); }
		ImGui::Spacing();
		ImGui::TextWrapped("Select a node in the tree to edit it. Grey labels use the default value; [x] removes a key.");
	}

	void EffectEditor::DrawNodeFields(ordered_json& node) {
		// 名前
		{
			std::string name = node.value("name", std::string());
			char buffer[128];
			strncpy_s(buffer, name.c_str(), _TRUNCATE);
			Label("name", true, nullptr);
			ImGui::SetNextItemWidth(-40.0f);
			ImGui::InputText("##name", buffer, sizeof(buffer));
			if (ImGui::IsItemDeactivatedAfterEdit()) { node["name"] = std::string(buffer); }
		}
		const std::string rendererType = node.contains("renderer") && node["renderer"].is_object()
			? node["renderer"].value("type", std::string("sprite")) : std::string("sprite");

		if (ImGui::CollapsingHeader("Spawn", ImGuiTreeNodeFlags_DefaultOpen)) {
			SubObject(node, "spawn", [&](ordered_json& s) {
				bool changed = false;
				changed |= TimeField("delay", s, "delay", 0.0f, "wait this long before the first particle", false);
				bool endless = s.value("count", 1) < 0;
				Label("endless", true, "keep emitting forever (needs an interval above 0)");
				if (ImGui::Checkbox("##endless", &endless)) {
					s["count"] = endless ? -1 : 10;
					if (endless && s.value("intervalFrames", 0.0f) <= 0.0f && s.value("intervalSeconds", 0.0f) <= 0.0f) { s["intervalFrames"] = 2; }
					changed = true;
				}
				if (!endless) { changed |= IntField("count", s, "count", 1, "how many particles in total", 0, 100000); }
				changed |= TimeField("interval", s, "interval", 0.0f, "time between emissions (0 = all at once at the delay)", false);
				changed |= IntField("per spawn", s, "perSpawn", 1, "particles per emission", 1, 10000);
				return changed;
			});
		}

		if (ImGui::CollapsingHeader("Shape", ImGuiTreeNodeFlags_DefaultOpen)) {
			SubObject(node, "shape", [&](ordered_json& s) {
				bool changed = false;
				changed |= EnumField("type", s, "type", { "point", "sphere", "circle", "box" }, "where particles are born (circle = flat ring on the ground, XZ)");
				const std::string type = s.value("type", std::string("point"));
				if (type == "sphere" || type == "circle") {
					changed |= NumberField("radius", s, "radius", 0.0f, 0.01f, "radius (m)", 0.0f, 1000.0f);
					changed |= BoolField("surface", s, "surface", false, "only on the surface / edge (not filled)");
				}
				if (type == "box") { changed |= VectorField("size", s, "size", { 1.0f, 1.0f, 1.0f }, 0.01f, "box size (m)"); }
				changed |= VectorField("offset", s, "offset", { 0.0f, 0.0f, 0.0f }, 0.01f, "move the birth place (m, parent local)");
				changed |= VectorField("direction", s, "direction", { 0.0f, 1.0f, 0.0f }, 0.01f, "the direction of speed");
				changed |= NumberField("spread", s, "spreadDegrees", 0.0f, 0.5f, "cone angle around the direction (degrees, 180 = all directions)", 0.0f, 180.0f);
				changed |= BoolField("radial", s, "radial", false, "move outward from the shape's center instead");
				return changed;
			});
		}

		if (ImGui::CollapsingHeader("Life & Motion", ImGuiTreeNodeFlags_DefaultOpen)) {
			TimeField("life", node, "life", 60.0f, "how long each particle lives", true);
			EnumField("follow", node, "follow", { "spawn", "always" },
				"spawn: leaves the parent after birth (trails stay behind)\nalways: moves with the parent");
			ValueField("speed", node, "speed", ordered_json(0.0), VType::kFloat, 0.05f, "speed along the direction (m per second)");
			ValueField("velocity", node, "velocity", ordered_json::array({ 0.0, 0.0, 0.0 }), VType::kVec3, 0.05f, "extra velocity (m per second)");
			VectorField("gravity", node, "gravity", { 0.0f, 0.0f, 0.0f }, 0.05f, "acceleration (m per second^2), e.g. [0, -9.8, 0]");
		}

		if (ImGui::CollapsingHeader("Look", ImGuiTreeNodeFlags_DefaultOpen)) {
			if (rendererType != "ring") {
				ValueField("size", node, "size", ordered_json(0.2), VType::kFloat, 0.01f,
					rendererType == "ribbon" ? "ribbon width (m)" : rendererType == "model" ? "model scale" : "sprite size (m)");
			}
			ValueField("color", node, "color", ordered_json::array({ 1.0, 1.0, 1.0, 1.0 }), VType::kColor, 0.01f, "color and opacity");
			ValueField("intensity", node, "intensity", ordered_json(1.0), VType::kFloat, 0.05f, "brightness; above 1 glows (bloom)");
			if (rendererType == "sprite") {
				ValueField("rotation", node, "rotation", ordered_json(0.0), VType::kFloat, 1.0f, "rotation on the screen (degrees)");
			} else {
				ValueField("angles", node, "angles", ordered_json::array({ 0.0, 0.0, 0.0 }), VType::kVec3, 1.0f, "orientation (degrees, X then Y then Z) on top of the parent's");
				if (rendererType != "ribbon") {
					ValueField("scale", node, "scale", ordered_json::array({ 1.0, 1.0, 1.0 }), VType::kVec3, 0.01f, "stretch (multiplies size)");
				}
			}
			ValueField("dissolve", node, "dissolve", ordered_json(0.0), VType::kFloat, 0.01f, "0 = solid, 1 = gone. Make it rise over life to crumble away");
		}

		if (ImGui::CollapsingHeader("Renderer", ImGuiTreeNodeFlags_DefaultOpen)) {
			SubObject(node, "renderer", [&](ordered_json& r) {
				bool changed = false;
				changed |= EnumField("type", r, "type", { "sprite", "ring", "model", "ribbon", "none" },
					"sprite: board facing the camera / ring: flat ring / model: a mesh / ribbon: a band joining the particles / none: draw nothing");
				const std::string type = r.value("type", std::string("sprite"));
				if (type != "none") {
					changed |= EnumField("blend", r, "blend", { "add", "normal" }, "add: glows / normal: smoke and solid things");
					changed |= StringField("texture", r, "texture", "drop a texture from Assets. empty = soft shape", "(soft shape)");
				}
				if (type == "sprite") {
					changed |= EnumField("align", r, "align", { "camera", "velocity" }, "velocity: stretch along the movement (line sparks)");
					if (r.value("align", std::string("camera")) == "velocity") {
						changed |= NumberField("stretch", r, "stretchSeconds", 0.05f, 0.005f, "extra length = speed x these seconds", 0.0f, 10.0f);
					}
				}
				if (type == "ribbon") {
					changed |= EnumField("align", r, "align", { "camera", "local" }, "camera: width faces the camera / local: width along the particle's up (+Y), for blade trails");
				}
				if (type == "model") {
					changed |= StringField("model", r, "model", "\"engine:sphere\", \"engine:cube\" or a folder under resources/ (drop from Assets)", "engine:sphere");
				}
				if (type == "ring") {
					changed |= ValueField("inner radius", r, "innerRadius", ordered_json(0.4), VType::kFloat, 0.01f, "inner radius (m)");
					changed |= ValueField("outer radius", r, "outerRadius", ordered_json(0.5), VType::kFloat, 0.01f, "outer radius (m)");
					changed |= ValueField("arc", r, "arcDegrees", ordered_json(360.0), VType::kFloat, 1.0f, "360 = full ring, less = a fan");
				}
				return changed;
			});
		}

		if (rendererType != "none" && ImGui::CollapsingHeader("Appearance")) {
			SubObject(node, "renderer", [&](ordered_json& r) {
				bool changed = false;
				changed |= VectorField("uv scroll", r, "uvScroll", { 0.0f, 0.0f }, 0.01f, "move the texture (images per second)");
				ImGui::SeparatorText("flipbook");
				SubObject(r, "flipbook", [&](ordered_json& f) {
					bool c = false;
					c |= IntField("columns", f, "columns", 1, "cut the texture into columns x rows pictures", 1, 64);
					c |= IntField("rows", f, "rows", 1, "", 1, 64);
					c |= IntField("count", f, "count", 0, "how many pictures (0 = all)", 0, 4096);
					c |= BoolField("over life", f, "overLife", !f.contains("fps"), "play once over the particle's life (off: loop at fps)");
					if (!f.value("overLife", !f.contains("fps"))) { c |= NumberField("fps", f, "fps", 30.0f, 0.5f, "pictures per second", 0.0f, 240.0f); }
					changed |= c;
					return c;
				});
				ImGui::SeparatorText("dissolve edge");
				changed |= NumberField("edge width", r, "dissolveEdgeWidth", 0.05f, 0.005f, "width of the glowing edge while dissolving", 0.0f, 1.0f);
				changed |= ColorField("edge color", r, "dissolveEdgeColor", { 1.0f, 0.6f, 0.2f }, "color of the dissolving edge");
				changed |= NumberField("edge glow", r, "dissolveEdgeIntensity", 4.0f, 0.05f, "brightness of the edge");
				ImGui::SeparatorText("rim (ring / model)");
				changed |= NumberField("rim power", r, "rimPower", 0.0f, 0.05f, "edges glow; 0 = off, larger = thinner edge", 0.0f, 32.0f);
				changed |= NumberField("rim glow", r, "rimIntensity", 2.0f, 0.05f, "brightness of the rim");
				changed |= BoolField("rim alpha", r, "rimAlpha", false, "the center is see-through (barriers, ghosts)");
				return changed;
			});
		}
	}
}
#endif
