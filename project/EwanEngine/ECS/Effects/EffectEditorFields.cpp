// エフェクトエディタの値の欄（インスペクタ）。値の4つの形（固定・範囲・始め→終わり・カーブ）の欄、
// 点をドラッグするカーブ、色の帯（グラデーション）。JSON を直接書き換える（変えたら EffectEditor が読み直す）
#include "EffectEditor.h"
#ifdef USE_IMGUI
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "externals/imgui/imgui.h"

#include "EffectAsset.h"
#include "ECS/EditorDragDrop.h"

using nlohmann::ordered_json;

namespace EwanEngine {

	//=============================================================================
	// 欄の部品
	//=============================================================================


	namespace {
		enum class VType { kFloat, kVec3, kColor };

		/// <summary>名前の欄の幅（値の欄をそろえる）</summary>
		constexpr float kLabelWidth = 130.0f;

		// ===== マウスを乗せたら説明を出す =====
		void Help(const char* text) {
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) { ImGui::SetTooltip("%s", text); }
		}

		// ===== 欄の名前 =====
		/// <summary>名前（無いキーは灰色＝既定値）と、値の欄を置く位置へ。マウスを乗せると説明と JSON のキー</summary>
		void Label(const char* label, bool present, const char* help, const char* key) {
			if (!present) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); }
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			if (!present) { ImGui::PopStyleColor(); }
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
				if (help && help[0] != '\0') { ImGui::SetTooltip("%s\nJSON: %s", help, key); } else { ImGui::SetTooltip("JSON: %s", key); }
			}
			ImGui::SameLine(kLabelWidth);
		}

		// ===== 既定値に戻すボタン =====
		/// <summary>書いてあるキーの右に [x]（消すと既定値に戻る）。押したら true</summary>
		bool ResetButton(bool present) {
			if (!present) { return false; }
			ImGui::SameLine();
			const bool pressed = ImGui::SmallButton("x");
			Help("このキーを消して既定値に戻す");
			return pressed;
		}

		//=============================================================================
		// 1つの値（数・[x,y,z]・[r,g,b,a]）
		//=============================================================================


		// ===== 数として読む =====
		float AsFloat(const ordered_json& j, float fallback = 0.0f) { return j.is_number() ? j.get<float>() : fallback; }

		// ===== 数の並びとして読む（4つ目は無ければ 1） =====
		void AsFloats(const ordered_json& j, float* out, int count, float fallback) {
			for (int i = 0; i < count; ++i) {
				out[i] = j.is_array() && static_cast<int>(j.size()) > i && j[i].is_number() ? j[i].get<float>() : (i == 3 ? 1.0f : fallback);
			}
		}

		// ===== 数の並びを JSON の配列に =====
		ordered_json Floats(const float* v, int count) {
			ordered_json a = ordered_json::array();
			for (int i = 0; i < count; ++i) { a.push_back(v[i]); }
			return a;
		}

		// ===== 1つの値の欄 =====
		bool ScalarEdit(const char* id, ordered_json& value, VType type, float speed) {
			ImGui::SetNextItemWidth(-40.0f);
			switch (type) {
			case VType::kFloat: {
				float f = AsFloat(value);
				if (ImGui::DragFloat(id, &f, speed, 0.0f, 0.0f, "%.3f")) { value = f; return true; }
				return false;
			}
			case VType::kVec3: {
				std::array<float, 3> v;
				AsFloats(value, v.data(), 3, 0.0f);
				if (ImGui::DragFloat3(id, v.data(), speed, 0.0f, 0.0f, "%.3f")) { value = Floats(v.data(), 3); return true; }
				return false;
			}
			case VType::kColor: {
				std::array<float, 4> v;
				AsFloats(value, v.data(), 4, 1.0f);
				if (ImGui::ColorEdit4(id, v.data(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaBar)) { value = Floats(v.data(), 4); return true; }
				return false;
			}
			}
			return false;
		}

		//=============================================================================
		// 値の4つの形
		//=============================================================================


		// ===== どの形か（0 固定・1 範囲・2 始め→終わり・3 カーブ） =====
		int FormOf(const ordered_json& v) {
			if (v.is_object()) {
				if (v.contains("random")) { return 1; }
				if (v.contains("from")) { return 2; }
				if (v.contains("curve")) { return 3; }
			}
			return 0;
		}

		// ===== 代表の値 =====
		/// <summary>形を変えるときに引き継ぐ代表の値（固定の値・範囲の小さい方・始め・曲線の最初の点）</summary>
		ordered_json FirstValue(const ordered_json& v) {
			switch (FormOf(v)) {
			case 1: return v["random"].is_array() && !v["random"].empty() ? v["random"][0] : ordered_json(0.0);
			case 2: return FormOf(v["from"]) == 1 ? v["from"]["random"][0] : v["from"];
			case 3: return v["curve"].is_array() && !v["curve"].empty() && v["curve"][0].is_array() ? v["curve"][0][1] : ordered_json(0.0);
			default: return v;
			}
		}

		// ===== 別の形に直す =====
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

		// ===== 点の値の成分を読む =====
		/// <summary>点の値（数かベクトル）を c 番目の成分で読む・書く</summary>
		float Component(const ordered_json& value, int c) {
			if (c < 0) { return AsFloat(value); }
			return value.is_array() && static_cast<int>(value.size()) > c && value[c].is_number() ? value[c].get<float>() : 0.0f;
		}

		// ===== 点の値の成分を書く =====
		void SetComponent(ordered_json& value, int c, float f) {
			if (c < 0) { value = f; return; }
			if (!value.is_array()) { value = ordered_json::array({ 0.0, 0.0, 0.0 }); }
			while (static_cast<int>(value.size()) <= c) { value.push_back(0.0); }
			value[c] = f;
		}

		// ===== 曲線の t での値 =====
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

		// ===== 点を t の順に並べ直す（選んでいる点の番号も付け直す） =====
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

		// ===== 曲線のグラフ =====
		/// <summary>
		/// 曲線のグラフ。横が寿命（0〜1）、縦が値。点をドラッグで動かす・ダブルクリックで足す・右クリックで消す。
		/// components が 3 ならベクトル（edit の成分だけ動かす。3本とも描く）
		/// </summary>
		bool CurveGraph(ordered_json& keys, int components, int edit) {
			bool changed = false;
			// ドラッグ中の点・選んだ点・縦の範囲は、ImGui の窓ごとの入れ物（GetStateStorage）に覚える（毎フレーム呼ばれる関数をまたいで残すため）
			ImGuiStorage* storage = ImGui::GetStateStorage();
			const ImGuiID dragId = ImGui::GetID("drag");
			const ImGuiID selectedId = ImGui::GetID("selected");
			const ImGuiID minId = ImGui::GetID("min");
			const ImGuiID maxId = ImGui::GetID("max");
			int drag = storage->GetInt(dragId, -1);
			int selected = storage->GetInt(selectedId, 0);

			// --- 縦の範囲 ---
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

			// --- 背景と目盛り ---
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
			std::array<char, 32> text;
			snprintf(text.data(), text.size(), "%.2f", hi);
			draw->AddText(ImVec2(p0.x + 3.0f, p0.y + 1.0f), IM_COL32(140, 140, 140, 255), text.data());
			snprintf(text.data(), text.size(), "%.2f", lo);
			draw->AddText(ImVec2(p0.x + 3.0f, p1.y - 15.0f), IM_COL32(140, 140, 140, 255), text.data());

			// --- 線 ---
			// 線（t の順につなぐ）。ベクトルは X 赤・Y 緑・Z 青、動かす成分を濃く
			std::vector<size_t> order(keys.size());
			for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return AsFloat(keys[a][0]) < AsFloat(keys[b][0]); });
			const std::array<ImU32, 3> lineColors = { IM_COL32(230, 90, 90, 255), IM_COL32(110, 210, 110, 255), IM_COL32(100, 140, 240, 255) };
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
			// --- 点 ---
			const int c = components > 0 ? edit : -1;
			for (size_t i = 0; i < keys.size(); ++i) {
				const ImVec2 p = toScreen(AsFloat(keys[i][0]), Component(keys[i][1], c));
				draw->AddCircleFilled(p, static_cast<int>(i) == selected ? 5.0f : 4.0f, static_cast<int>(i) == selected ? IM_COL32(255, 200, 80, 255) : IM_COL32(220, 220, 220, 255));
			}

			// --- マウスで足す・消す・動かす ---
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
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("点をドラッグで動かす / ダブルクリックで足す / 右クリックで消す"); }
			storage->SetInt(dragId, drag);
			storage->SetInt(selectedId, selected);

			// --- 選んだ点を数で ---
			if (selected >= 0 && selected < static_cast<int>(keys.size())) {
				ImGui::SetNextItemWidth(70.0f);
				float t = AsFloat(keys[selected][0]);
				if (ImGui::DragFloat("##t", &t, 0.005f, 0.0f, 1.0f, "t %.3f")) { keys[selected][0] = (std::clamp)(t, 0.0f, 1.0f); changed = true; }
				ImGui::SameLine();
				changed |= ScalarEdit("##pointValue", keys[selected][1], components > 0 ? VType::kVec3 : VType::kFloat, 0.01f);
			}
			return changed;
		}

		// ===== 色の値を ImGui の色に =====
		ImU32 ToColor(const ordered_json& v, bool withAlpha) {
			std::array<float, 4> c;
			AsFloats(v, c.data(), 4, 1.0f);
			auto u8 = [](float f) { return static_cast<int>((std::clamp)(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
			return IM_COL32(u8(c[0]), u8(c[1]), u8(c[2]), withAlpha ? u8(c[3]) : 255);
		}

		// ===== 色の曲線の帯 =====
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

			// --- 帯（上は色、下の細い所は不透明度） ---
			std::vector<size_t> order(keys.size());
			for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return AsFloat(keys[a][0]) < AsFloat(keys[b][0]); });
			auto xOf = [&](float t) { return p0.x + (std::clamp)(t, 0.0f, 1.0f) * width; };
			auto alphaGray = [](const ordered_json& v) {
				std::array<float, 4> c;
				AsFloats(v, c.data(), 4, 1.0f);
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
			// --- 印 ---
			const float markerTop = p0.y + barHeight + alphaHeight + 1.0f;
			for (size_t i = 0; i < keys.size(); ++i) {
				const float x = xOf(AsFloat(keys[i][0]));
				const bool isSelected = static_cast<int>(i) == selected;
				draw->AddTriangleFilled(ImVec2(x, markerTop), ImVec2(x - 6.0f, markerTop + markerHeight), ImVec2(x + 6.0f, markerTop + markerHeight), ToColor(keys[i][1], false));
				draw->AddTriangle(ImVec2(x, markerTop), ImVec2(x - 6.0f, markerTop + markerHeight), ImVec2(x + 6.0f, markerTop + markerHeight),
					isSelected ? IM_COL32(255, 200, 80, 255) : IM_COL32(200, 200, 200, 255), isSelected ? 2.0f : 1.0f);
			}

			// --- マウスで足す・消す・動かす ---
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
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("印をドラッグで動かす / 帯をダブルクリックで足す / 印を右クリックで消す\n下の細い帯は不透明度（白 = 不透明）"); }
			storage->SetInt(dragId, drag);
			storage->SetInt(selectedId, selected);

			// --- 選んだ印を数で ---
			if (selected >= 0 && selected < static_cast<int>(keys.size())) {
				ImGui::SetNextItemWidth(70.0f);
				float t = AsFloat(keys[selected][0]);
				if (ImGui::DragFloat("##t", &t, 0.005f, 0.0f, 1.0f, "t %.3f")) { keys[selected][0] = (std::clamp)(t, 0.0f, 1.0f); changed = true; }
				ImGui::SameLine();
				changed |= ScalarEdit("##pointColor", keys[selected][1], VType::kColor, 0.01f);
			}
			return changed;
		}

		// ===== 値の4つの形の欄 =====
		/// <summary>
		/// 値の4つの形の欄。node[key] を書き換える（無ければ def を見せ、触ったら書く）。onlyConstant なら固定と範囲だけ（寿命）
		/// </summary>
		bool ValueField(const char* label, ordered_json& owner, const char* key, const ordered_json& def, VType type, float speed,
			const char* help, bool onlyConstant = false) {
			// --- 名前と形 ---
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			ordered_json value = present ? owner[key] : def;
			int form = FormOf(value);
			Label(label, present, help, key);
			const std::array<const char*, 4> forms = { "固定", "範囲", "始め → 終わり", "カーブ" };
			ImGui::SetNextItemWidth(100.0f);
			if (ImGui::Combo("##form", &form, forms.data(), onlyConstant ? 2 : static_cast<int>(forms.size()))) { value = ToForm(value, form); }
			Help("固定: 1つの値 / 範囲: 粒が出るときに2つの値の間から1つ選ぶ\n始め → 終わり: 粒の寿命の始めから終わりへ / カーブ: 寿命の中の点をつなぐ");
			bool reset = ResetButton(present);

			// --- 形ごとの値の欄 ---
			ImGui::Indent(16.0f);
			switch (FormOf(value)) {
			case 0:
				ScalarEdit("##v", value, type, speed);
				break;
			case 1:
				ScalarEdit("最小##r", value["random"][0], type, speed);
				ScalarEdit("最大##r", value["random"][1], type, speed);
				break;
			case 2:
				for (const char* side : { "from", "to" }) {
					ImGui::PushID(side);
					bool random = FormOf(value[side]) == 1;
					if (ImGui::Checkbox("範囲", &random)) {
						value[side] = random ? ordered_json{ { "random", ordered_json::array({ value[side], value[side] }) } } : FirstValue(value[side]);
					}
					Help("この端を、2つの値の間から粒ごとに選ぶ");
					ImGui::SameLine();
					ImGui::TextUnformatted(std::string_view(side) == "from" ? "始め" : "終わり");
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
					const std::array<const char*, 4> eases = { "linear", "in", "out", "inOut" };
					int ease = 0;
					const std::string current = value.value("ease", std::string("linear"));
					for (int i = 0; i < static_cast<int>(eases.size()); ++i) { if (current == eases[i]) { ease = i; } }
					ImGui::SetNextItemWidth(100.0f);
					if (ImGui::Combo("緩急", &ease, eases.data(), static_cast<int>(eases.size()))) { value["ease"] = eases[ease]; }
					Help("in: ゆっくり始まる / out: ゆっくり終わる（速く動いて落ち着く）/ inOut: 両端がゆっくり\nJSON: ease");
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

			// --- 変わったら JSON へ書く ---
			if (reset) { owner.erase(key); return true; }
			if (present ? owner[key] != value : value != def) { owner[key] = value; return true; }
			return false;
		}

		//=============================================================================
		// ふつうの欄（無ければ既定値を見せ、触ったら書く）
		//=============================================================================


		// ===== 数の欄 =====
		bool NumberField(const char* label, ordered_json& owner, const char* key, float def, float speed, const char* help, float lo = 0.0f, float hi = 0.0f) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			float v = present ? AsFloat(owner[key], def) : def;
			Label(label, present, help, key);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::DragFloat("##v", &v, speed, lo, hi, "%.3f");
			if (changed) { owner[key] = v; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== 整数の欄 =====
		bool IntField(const char* label, ordered_json& owner, const char* key, int def, const char* help, int lo, int hi) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			int v = present && owner[key].is_number() ? owner[key].get<int>() : def;
			Label(label, present, help, key);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::DragInt("##v", &v, 0.2f, lo, hi);
			if (changed) { owner[key] = (std::clamp)(v, lo, hi); }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== 真偽の欄 =====
		bool BoolField(const char* label, ordered_json& owner, const char* key, bool def, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			bool v = present && owner[key].is_boolean() ? owner[key].get<bool>() : def;
			Label(label, present, help, key);
			bool changed = ImGui::Checkbox("##v", &v);
			if (changed) { owner[key] = v; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== 決まった名前から選ぶ欄 =====
		bool EnumField(const char* label, ordered_json& owner, const char* key, const std::vector<const char*>& options, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			const std::string current = present && owner[key].is_string() ? owner[key].get<std::string>() : options.front();
			int index = 0;
			for (size_t i = 0; i < options.size(); ++i) { if (current == options[i]) { index = static_cast<int>(i); } }
			Label(label, present, help, key);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::Combo("##v", &index, options.data(), static_cast<int>(options.size()));
			if (changed) { owner[key] = options[index]; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== [x, y]・[x, y, z] の欄 =====
		bool VectorField(const char* label, ordered_json& owner, const char* key, std::initializer_list<float> def, float speed, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			const int count = static_cast<int>(def.size());
			std::array<float, 3> v = {};
			std::copy(def.begin(), def.end(), v.begin());
			if (present) { AsFloats(owner[key], v.data(), count, 0.0f); }
			Label(label, present, help, key);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = count == 2 ? ImGui::DragFloat2("##v", v.data(), speed, 0.0f, 0.0f, "%.3f") : ImGui::DragFloat3("##v", v.data(), speed, 0.0f, 0.0f, "%.3f");
			if (changed) { owner[key] = Floats(v.data(), count); }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== 色（RGB）の欄 =====
		bool ColorField(const char* label, ordered_json& owner, const char* key, std::initializer_list<float> def, const char* help) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			std::array<float, 3> v = {};
			std::copy(def.begin(), def.end(), v.begin());
			if (present) { AsFloats(owner[key], v.data(), 3, 0.0f); }
			Label(label, present, help, key);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = ImGui::ColorEdit3("##v", v.data(), ImGuiColorEditFlags_Float);
			if (changed) { owner[key] = Floats(v.data(), 3); }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== 文字の欄 =====
		/// <summary>文字の欄。Assets パネルから絵・モデルを落とせる</summary>
		bool StringField(const char* label, ordered_json& owner, const char* key, const char* help, const char* hint) {
			ImGui::PushID(key);
			const bool present = owner.contains(key);
			std::string v = present && owner[key].is_string() ? owner[key].get<std::string>() : std::string();
			std::array<char, 260> buffer;
			strncpy_s(buffer.data(), buffer.size(), v.c_str(), _TRUNCATE);
			Label(label, present, help, key);
			ImGui::SetNextItemWidth(-40.0f);
			bool changed = false;
			if (ImGui::InputTextWithHint("##v", hint, buffer.data(), buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue)) { v = buffer.data(); changed = true; }
			if (ImGui::IsItemDeactivatedAfterEdit()) { v = buffer.data(); changed = true; }
			if (EditorDragDrop::AcceptAssetInto(v)) { changed = true; }
			if (changed) { owner[key] = v; }
			if (ResetButton(present)) { owner.erase(key); changed = true; }
			ImGui::PopID();
			return changed;
		}

		// ===== 時間の欄（フレームか秒） =====
		/// <summary>
		/// 時間の欄（"lifeFrames" か "lifeSeconds"）。単位を選べ、変えると値を直してキーも書き換える。
		/// valueForms なら固定と範囲（寿命）、そうでなければ数だけ
		/// </summary>
		bool TimeField(const char* label, ordered_json& owner, const char* base, float defFrames, const char* help, bool valueForms) {
			ImGui::PushID(base);
			const std::string framesKey = std::string(base) + "Frames";
			const std::string secondsKey = std::string(base) + "Seconds";
			// --- 値 ---
			bool seconds = owner.contains(secondsKey) && !owner.contains(framesKey);
			bool changed = false;
			const std::string& key = seconds ? secondsKey : framesKey;
			const ordered_json def = seconds ? ordered_json(defFrames / 60.0f) : ordered_json(defFrames);
			if (valueForms) {
				changed = ValueField(label, owner, key.c_str(), def, VType::kFloat, seconds ? 0.01f : 0.5f, help, true);
			} else {
				changed = NumberField(label, owner, key.c_str(), def.get<float>(), seconds ? 0.01f : 0.5f, help, 0.0f, 100000.0f);
			}
			// --- 単位 ---
			// 単位: 変えると値を直す（60 フレーム = 1 秒）
			ImGui::Indent(16.0f);
			int unit = seconds ? 1 : 0;
			const std::array<const char*, 2> units = { "フレーム", "秒" };
			ImGui::SetNextItemWidth(100.0f);
			if (ImGui::Combo("単位", &unit, units.data(), static_cast<int>(units.size())) && (unit == 1) != seconds) {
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
			Help("フレーム: 60 で1秒（格闘の発生・硬直と合わせやすい）/ 秒\n変えると値を直し、キーも ...Frames / ...Seconds に書き換える");
			ImGui::Unindent(16.0f);
			ImGui::PopID();
			return changed;
		}

		// ===== 部分のオブジェクトを写しで編集する =====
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

	//=============================================================================
	// インスペクタ
	//=============================================================================


	// ===== 選んでいる物の欄 =====
	void EffectEditor::DrawInspector() {
		ordered_json* node = FindNode(selected_);
		if (!node) {
			DrawEffectSettings();
			return;
		}
		DrawNodeFields(*node);
	}

	// ===== エフェクト全体の設定の欄 =====
	void EffectEditor::DrawEffectSettings() {
		ImGui::SeparatorText("エフェクト全体");
		ImGui::TextDisabled("%s", path_.c_str());
		EnumField("時間", doc_, "time", { "game", "ignoreHitStop", "unscaled" },
			"game: スローとヒットストップが効く（既定）\nignoreHitStop: ヒットストップでも止まらない（スローは効く）\nunscaled: どちらも効かない");
		std::string description = doc_.value("description", std::string());
		std::array<char, 1024> buffer;
		strncpy_s(buffer.data(), buffer.size(), description.c_str(), _TRUNCATE);
		ImGui::TextUnformatted("説明");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("このエフェクトのメモ\nJSON: description"); }
		ImGui::InputTextMultiline("##description", buffer.data(), buffer.size(), ImVec2(-1.0f, 80.0f));
		if (ImGui::IsItemDeactivatedAfterEdit()) { doc_["description"] = std::string(buffer.data()); }
		ImGui::Spacing();
		ImGui::TextWrapped("木でノードを選ぶと、その値を編集できます。灰色の名前は書いていない（既定値）、x で消して既定値へ戻します。");
	}

	// ===== ノード1つの欄 =====
	void EffectEditor::DrawNodeFields(ordered_json& node) {
		// --- 名前 ---
		{
			std::string name = node.value("name", std::string());
			std::array<char, 128> buffer;
			strncpy_s(buffer.data(), buffer.size(), name.c_str(), _TRUNCATE);
			Label("名前", true, nullptr, "name");
			ImGui::SetNextItemWidth(-40.0f);
			ImGui::InputText("##name", buffer.data(), buffer.size());
			if (ImGui::IsItemDeactivatedAfterEdit()) { node["name"] = std::string(buffer.data()); }
		}
		const std::string rendererType = node.contains("renderer") && node["renderer"].is_object()
			? node["renderer"].value("type", std::string("sprite")) : std::string("sprite");

		// --- 出方 ---
		if (ImGui::CollapsingHeader("出方", ImGuiTreeNodeFlags_DefaultOpen)) {
			SubObject(node, "spawn", [&](ordered_json& s) {
				bool changed = false;
				changed |= TimeField("遅れ", s, "delay", 0.0f, "最初の粒を出すまで待つ時間", false);
				bool endless = s.value("count", 1) < 0;
				Label("終わり無く", true, "ずっと出し続ける（間隔が 0 より大きいこと）。count が -1 になる", "count");
				if (ImGui::Checkbox("##endless", &endless)) {
					s["count"] = endless ? -1 : 10;
					if (endless && s.value("intervalFrames", 0.0f) <= 0.0f && s.value("intervalSeconds", 0.0f) <= 0.0f) { s["intervalFrames"] = 2; }
					changed = true;
				}
				if (!endless) { changed |= IntField("数", s, "count", 1, "出す粒の合計", 0, 100000); }
				changed |= TimeField("間隔", s, "interval", 0.0f, "出す間隔（0 なら遅れの時にまとめて全部）", false);
				changed |= IntField("1回に出す数", s, "perSpawn", 1, "1回の間隔で出す粒の数", 1, 10000);
				return changed;
			});
		}

		// --- 出る場所 ---
		if (ImGui::CollapsingHeader("出る場所", ImGuiTreeNodeFlags_DefaultOpen)) {
			SubObject(node, "shape", [&](ordered_json& s) {
				bool changed = false;
				changed |= EnumField("形", s, "type", { "point", "sphere", "circle", "box", "model" }, "粒が出る所の形（point: 点 / sphere: 球 / circle: 地面と平行な円 / box: 箱 / model: モデルの表面。GPU のノードだけ）");
				const std::string type = s.value("type", std::string("point"));
				if (type == "sphere" || type == "circle") {
					changed |= NumberField("半径", s, "radius", 0.0f, 0.01f, "半径（m）", 0.0f, 1000.0f);
					changed |= BoolField("面だけ", s, "surface", false, "中を埋めず、面（円なら縁）の上だけに出す");
				}
				if (type == "box") { changed |= VectorField("大きさ", s, "size", { 1.0f, 1.0f, 1.0f }, 0.01f, "箱の大きさ（m）"); }
				if (type == "model") {
					changed |= StringField("モデル", s, "model", "engine:sphere・engine:cube か、resources/ の下のフォルダの名前", "engine:sphere");
					changed |= VectorField("倍率", s, "size", { 1.0f, 1.0f, 1.0f }, 0.01f, "モデルの倍率");
				}
				changed |= VectorField("ずらす", s, "offset", { 0.0f, 0.0f, 0.0f }, 0.01f, "出る所をずらす（m・親のローカル）");
				changed |= VectorField("向き", s, "direction", { 0.0f, 1.0f, 0.0f }, 0.01f, "速さ（speed）の向き");
				changed |= NumberField("広がり（度）", s, "spreadDegrees", 0.0f, 0.5f, "向きのまわりの円すいの開き（180 で全方向）", 0.0f, 180.0f);
				changed |= BoolField("外へ", s, "radial", false, "向きの代わりに、形の中心から外へ向かう");
				return changed;
			});
		}

		// --- GPU で動かす（計算と力） ---
		if (rendererType == "sprite" && !node.contains("children")) {
			if (ImGui::CollapsingHeader("GPU で動かす", ImGuiTreeNodeFlags_DefaultOpen)) {
				EnumField("計算", node, "simulation", { "cpu", "gpu" }, "gpu: 数万粒を GPU で動かす（子を持たない sprite だけ。親に付くは spawn だけ）");
				if (node.value("simulation", std::string("cpu")) == "gpu") {
					SubObject(node, "forces", [&](ordered_json& f) {
						bool changed = false;
						changed |= NumberField("空気の抵抗", f, "drag", 0.0f, 0.01f, "力で付いた速度が 1 秒に失う割合", 0.0f, 100.0f);
						SubObject(f, "wind", [&](ordered_json& s) {
							bool c = VectorField("風の速度", s, "velocity", { 0.0f, 0.0f, 0.0f }, 0.05f, "風の速度（m/秒）");
							c |= NumberField("風の強さ", s, "strength", 1.0f, 0.01f, "風の速度へ寄る強さ（1 秒あたり）", 0.0f, 100.0f);
							changed |= c;
							return c;
						});
						SubObject(f, "vortex", [&](ordered_json& s) {
							bool c = NumberField("渦の強さ", s, "strength", 0.0f, 0.05f, "軸のまわりに回す力（m/秒²）");
							c |= NumberField("中心へ引く", s, "pull", 0.0f, 0.05f, "中心へ引く力（m/秒²）");
							c |= VectorField("渦の軸", s, "axis", { 0.0f, 1.0f, 0.0f }, 0.01f, "回る軸の向き");
							c |= VectorField("渦の中心", s, "center", { 0.0f, 0.0f, 0.0f }, 0.01f, "出た時の親の場所からのずれ（m）");
							changed |= c;
							return c;
						});
						SubObject(f, "curl", [&](ordered_json& s) {
							bool c = NumberField("うねりの強さ", s, "strength", 0.0f, 0.05f, "カールノイズ（渦を巻く流れ）の強さ（m/秒²）");
							c |= NumberField("うねりの細かさ", s, "scale", 1.0f, 0.01f, "大きいほど細かくうねる", 0.001f, 100.0f);
							c |= NumberField("うねりの流れ", s, "speed", 0.5f, 0.01f, "うねりの形が変わっていく速さ");
							changed |= c;
							return c;
						});
						bool hasFloor = f.contains("floor");
						Label("床", true, "決めた高さの床で跳ね返る（見た目だけ。ゲームの当たり判定とは関係ない）", "floor");
						if (ImGui::Checkbox("##floor", &hasFloor)) {
							if (hasFloor) { f["floor"] = ordered_json{ { "height", 0.0 } }; } else { f.erase("floor"); }
							changed = true;
						}
						if (hasFloor) {
							SubObject(f, "floor", [&](ordered_json& s) {
								bool c = NumberField("床の高さ", s, "height", 0.0f, 0.01f, "ワールドの高さ（m）");
								c |= NumberField("跳ね返り", s, "bounce", 0.5f, 0.01f, "跳ね返る速さの割合", 0.0f, 1.0f);
								c |= NumberField("すべり", s, "friction", 0.2f, 0.01f, "床に当たったときに失う横の速さの割合", 0.0f, 1.0f);
								c |= BoolField("当たると消える", s, "kill", false, "跳ね返らずに消える");
								changed |= c;
								return c;
							});
						}
						return changed;
					});
				}
			}
		}

		// --- 寿命と動き ---
		if (ImGui::CollapsingHeader("寿命と動き", ImGuiTreeNodeFlags_DefaultOpen)) {
			TimeField("寿命", node, "life", 60.0f, "粒1つが生きている時間", true);
			EnumField("親に付く", node, "follow", { "spawn", "always" },
				"spawn: 出たら親から離れて動く（軌跡が残る）\nalways: 親に付いて動く");
			ValueField("速さ", node, "speed", ordered_json(0.0), VType::kFloat, 0.05f, "向きに沿った速さ（m/秒）");
			ValueField("足す速度", node, "velocity", ordered_json::array({ 0.0, 0.0, 0.0 }), VType::kVec3, 0.05f, "さらに足す速度（m/秒）");
			VectorField("重力", node, "gravity", { 0.0f, 0.0f, 0.0f }, 0.05f, "加速度（m/秒²）。地球なら [0, -9.8, 0]");
		}

		// --- 見た目 ---
		if (ImGui::CollapsingHeader("見た目", ImGuiTreeNodeFlags_DefaultOpen)) {
			if (rendererType != "ring") {
				ValueField("大きさ", node, "size", ordered_json(0.2), VType::kFloat, 0.01f,
					rendererType == "ribbon" ? "帯の幅（m）" : rendererType == "model" ? "モデルの倍率" : "板の一辺（m）");
			}
			ValueField("色", node, "color", ordered_json::array({ 1.0, 1.0, 1.0, 1.0 }), VType::kColor, 0.01f, "色と不透明度");
			ValueField("明るさ", node, "intensity", ordered_json(1.0), VType::kFloat, 0.05f, "明るさの倍率。1 を超えるとブルームで光る");
			if (rendererType == "sprite") {
				ValueField("回転（度）", node, "rotation", ordered_json(0.0), VType::kFloat, 1.0f, "画面の中での回転");
			} else {
				ValueField("向き（度）", node, "angles", ordered_json::array({ 0.0, 0.0, 0.0 }), VType::kVec3, 1.0f, "X → Y → Z の順に回す角度。親の向きに重ねる。寿命で変えると回る");
				if (rendererType != "ribbon") {
					ValueField("伸び", node, "scale", ordered_json::array({ 1.0, 1.0, 1.0 }), VType::kVec3, 0.01f, "軸ごとの伸び（大きさに掛ける）");
				}
			}
			ValueField("溶ける", node, "dissolve", ordered_json(0.0), VType::kFloat, 0.01f, "0 = そのまま、1 = 全部消える。寿命で 0 → 1 にすると崩れて消える");
		}

		// --- 描き方 ---
		if (ImGui::CollapsingHeader("描き方", ImGuiTreeNodeFlags_DefaultOpen)) {
			SubObject(node, "renderer", [&](ordered_json& r) {
				bool changed = false;
				changed |= EnumField("種類", r, "type", { "sprite", "ring", "model", "ribbon", "none" },
					"sprite: カメラを向く板 / ring: 寝た輪 / model: モデル / ribbon: 粒をつないだ帯 / none: 描かない");
				const std::string type = r.value("type", std::string("sprite"));
				if (type != "none") {
					changed |= EnumField("合成", r, "blend", { "add", "normal" }, "add: 足して光る / normal: 煙や光らない物");
					changed |= StringField("絵", r, "texture", "Assets から絵を落とせる。空ならやわらかい形", "（やわらかい形）");
				}
				if (type == "sprite") {
					changed |= EnumField("向け方", r, "align", { "camera", "velocity" }, "camera: カメラを向く / velocity: 動く向きに伸びる（線の火花）");
					if (r.value("align", std::string("camera")) == "velocity") {
						changed |= NumberField("伸び（秒）", r, "stretchSeconds", 0.05f, 0.005f, "速さ × この秒だけ長くする", 0.0f, 10.0f);
					}
				}
				if (type == "ribbon") {
					changed |= EnumField("向け方", r, "align", { "camera", "local" }, "camera: 幅がカメラを向く / local: 幅が粒の上（+Y）の向き（剣の軌跡）");
				}
				if (type == "model") {
					changed |= StringField("モデル", r, "model", "engine:sphere・engine:cube か、resources/ の下のフォルダの名前（Assets から落とせる）", "engine:sphere");
				}
				if (type == "ring") {
					changed |= ValueField("内の半径", r, "innerRadius", ordered_json(0.4), VType::kFloat, 0.01f, "内側の半径（m）");
					changed |= ValueField("外の半径", r, "outerRadius", ordered_json(0.5), VType::kFloat, 0.01f, "外側の半径（m）");
					changed |= ValueField("開き（度）", r, "arcDegrees", ordered_json(360.0), VType::kFloat, 1.0f, "360 で丸ごと、小さくすると扇");
				}
				return changed;
			});
		}

		// --- 見た目の項目 ---
		if (rendererType != "none" && ImGui::CollapsingHeader("見た目の項目")) {
			SubObject(node, "renderer", [&](ordered_json& r) {
				bool changed = false;
				changed |= VectorField("絵の流れ", r, "uvScroll", { 0.0f, 0.0f }, 0.01f, "絵を流す速さ（1秒に絵の何枚分）");
				ImGui::SeparatorText("パラパラ漫画");
				SubObject(r, "flipbook", [&](ordered_json& f) {
					bool c = false;
					c |= IntField("横の数", f, "columns", 1, "絵を 横 × 縦 のコマに切る", 1, 64);
					c |= IntField("縦の数", f, "rows", 1, "", 1, 64);
					c |= IntField("コマの数", f, "count", 0, "使うコマの数（0 なら全部）", 0, 4096);
					c |= BoolField("寿命で1回", f, "overLife", !f.contains("fps"), "粒の寿命の間に1回通す（外すと fps の速さで繰り返す）");
					if (!f.value("overLife", !f.contains("fps"))) { c |= NumberField("1秒のコマ数", f, "fps", 30.0f, 0.5f, "1秒に進むコマの数", 0.0f, 240.0f); }
					changed |= c;
					return c;
				});
				ImGui::SeparatorText("溶ける縁");
				changed |= NumberField("縁の幅", r, "dissolveEdgeWidth", 0.05f, 0.005f, "溶けている所の光る縁の幅", 0.0f, 1.0f);
				changed |= ColorField("縁の色", r, "dissolveEdgeColor", { 1.0f, 0.6f, 0.2f }, "溶けている縁の色");
				changed |= NumberField("縁の明るさ", r, "dissolveEdgeIntensity", 4.0f, 0.05f, "溶けている縁の明るさ");
				ImGui::SeparatorText("縁の光（輪・モデル）");
				changed |= NumberField("縁の鋭さ", r, "rimPower", 0.0f, 0.05f, "面がカメラに対して横を向く所を光らせる。0 で無し、大きいほど縁が細い", 0.0f, 32.0f);
				changed |= NumberField("縁の光の強さ", r, "rimIntensity", 2.0f, 0.05f, "縁の光の明るさ");
				changed |= BoolField("真ん中を透かす", r, "rimAlpha", false, "縁ほど不透明にして、真ん中を透かす（バリア・霊体）");
				return changed;
			});
		}
	}
}
#endif
