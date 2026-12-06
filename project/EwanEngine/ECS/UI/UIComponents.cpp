#include "UIComponents.h"

#include <array>

#include "UIEdit.h"
#include "ECS/EditorLabels.h"
#include "ECS/InspectContext.h"
#include "ECS/World.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// JSON の道具
		//=============================================================================


		// ===== 2つの数を読む =====
		Vector2 ReadVector2(const json& j, const char* key, const Vector2& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 2) { return fallback; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>() };
		}

		// ===== 3つの数を読む =====
		MyMath::Vector3 ReadVector3(const json& j, const char* key, const MyMath::Vector3& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 3) { return fallback; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>(), a[2].get<float>() };
		}

		// ===== 4つの数を読む =====
		Vector4 ReadVector4(const json& j, const char* key, const Vector4& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 4) { return fallback; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>(), a[2].get<float>(), a[3].get<float>() };
		}

		// ===== 2つの数を書く =====
		json Write(const Vector2& v) { return json::array({ v.x, v.y }); }

		// ===== 4つの数を書く =====
		json Write(const Vector4& v) { return json::array({ v.x, v.y, v.z, v.w }); }
	}

	//=============================================================================
	// UIRect 部品
	//=============================================================================


	// ===== JSON から読む =====
	void UIRectComponent::Load(const json& j) {
		parent = j.value("parent", parent);
		// 前の形（1点の anchor）は、伸びない点として読む
		if (j.contains("anchor")) { anchorMin = anchorMax = ReadVector2(j, "anchor", anchorMin); }
		anchorMin = ReadVector2(j, "anchorMin", anchorMin);
		anchorMax = ReadVector2(j, "anchorMax", anchorMax);
		position = ReadVector2(j, "position", position);
		size = ReadVector2(j, "size", size);
		pivot = ReadVector2(j, "pivot", pivot);
		scale = ReadVector2(j, "scale", scale);
		opacity = j.value("opacity", opacity);
		order = j.value("order", order);
		visible = j.value("visible", visible);
		worldAnchor = j.value("worldAnchor", worldAnchor);
		worldPoint = ReadVector3(j, "worldPoint", worldPoint);
		worldFollow = j.value("worldFollow", worldFollow);
	}

	// ===== JSON に書く =====
	json UIRectComponent::Save() const {
		json j = {
			{ "anchorMin", Write(anchorMin) },
			{ "anchorMax", Write(anchorMax) },
			{ "position", Write(position) },
			{ "size", Write(size) },
			{ "pivot", Write(pivot) },
			{ "order", order },
			{ "visible", visible },
		};
		if (!parent.empty()) { j["parent"] = parent; }
		// 拡大と不透明度は、既定のままなら書かない（今のシーンのファイルを変えないように）
		if (scale.x != 1.0f || scale.y != 1.0f) { j["scale"] = Write(scale); }
		if (opacity != 1.0f) { j["opacity"] = opacity; }
		// 3D の点に置くのは、使うときだけ書く（今のシーンのファイルを変えないように）
		if (worldAnchor) {
			j["worldAnchor"] = true;
			j["worldPoint"] = json::array({ worldPoint.x, worldPoint.y, worldPoint.z });
			if (!worldFollow.empty()) { j["worldFollow"] = worldFollow; }
		}
		return j;
	}

	// ===== Inspector の欄 =====
	void UIRectComponent::Inspect() {
#ifdef USE_IMGUI
		// --- アンカーのプリセット（4×4。横: 左・真ん中・右・伸びる / 縦: 上・真ん中・下・伸びる） ---
		// 今のアンカーが当てはまる升目を光らせる
		auto indexOf = [](float lo, float hi) {
			if (lo == 0.0f && hi == 1.0f) { return 3; }
			if (lo != hi) { return -1; }
			if (lo == 0.0f) { return 0; }
			if (lo == 0.5f) { return 1; }
			if (lo == 1.0f) { return 2; }
			return -1;
		};
		const int currentX = indexOf(anchorMin.x, anchorMax.x);
		const int currentY = indexOf(anchorMin.y, anchorMax.y);
		static bool matchPosition = false;
		World* world = InspectContext::world;
		Entity* entity = InspectContext::entity;

		ImGui::TextDisabled("アンカーのプリセット");
		constexpr float kCell = 30.0f;
		constexpr std::array kValues = { 0.0f, 0.5f, 1.0f };
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		for (int y = 0; y < 4; ++y) {
			for (int x = 0; x < 4; ++x) {
				ImGui::PushID(y * 4 + x);
				if (x > 0) { ImGui::SameLine(0.0f, 3.0f); }
				const bool current = x == currentX && y == currentY;
				if (current) { ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive)); }
				const bool clicked = ImGui::Button("##preset", { kCell, kCell });
				if (current) { ImGui::PopStyleColor(); }
				// 升目の絵: 外の四角（親）と、アンカーの置き場（点なら小さな四角、伸びるなら棒）
				const ImVec2 a = ImGui::GetItemRectMin();
				const ImVec2 b = ImGui::GetItemRectMax();
				const float inset = 6.0f;
				const ImVec2 p0 = { a.x + inset, a.y + inset }, p1 = { b.x - inset, b.y - inset };
				drawList->AddRect(p0, p1, IM_COL32(200, 200, 200, 160));
				const float w = p1.x - p0.x, h = p1.y - p0.y;
				const float x0 = x == 3 ? p0.x : p0.x + w * kValues[x] - 2.5f, x1 = x == 3 ? p1.x : p0.x + w * kValues[x] + 2.5f;
				const float y0 = y == 3 ? p0.y : p0.y + h * kValues[y] - 2.5f, y1 = y == 3 ? p1.y : p0.y + h * kValues[y] + 2.5f;
				drawList->AddRectFilled({ x0, y0 }, { x1, y1 }, IM_COL32(255, 200, 60, 230));
				if (clicked && world && entity) {
					UIEdit::ApplyAnchorPreset(*world, *entity, x, y, matchPosition, UILayout::RootWidthForScreen());
				}
				static constexpr std::array kX = { "左", "真ん中", "右", "横に伸びる" };
				static constexpr std::array kY = { "上", "真ん中", "下", "縦に伸びる" };
				ImGui::SetItemTooltip("%s・%s", kY[y], kX[x]);
				ImGui::PopID();
			}
		}
		ImGui::Checkbox("位置と基準点も合わせる", &matchPosition);
		ImGui::SetItemTooltip("外: アンカーだけ変える（画面の上の四角はそのまま）\n入: 基準点もアンカーに合わせ、点ならその点にぴったり、伸びるなら親いっぱいにする");
		ImGui::Separator();

		// --- 欄（決まった順） ---
		std::array<char, 128> buffer = {};
		parent.copy(buffer.data(), buffer.size() - 1);
		if (ImGui::InputText(EditorLabels::Label("parent"), buffer.data(), buffer.size())) { parent = buffer.data(); }
		EditorLabels::Help("parent");
		ImGui::DragFloat2(EditorLabels::Label("anchorMin"), &anchorMin.x, 0.01f, 0.0f, 1.0f);
		EditorLabels::Help("anchorMin");
		ImGui::DragFloat2(EditorLabels::Label("anchorMax"), &anchorMax.x, 0.01f, 0.0f, 1.0f);
		EditorLabels::Help("anchorMax");
		ImGui::DragFloat2(EditorLabels::Label("pivot"), &pivot.x, 0.01f, 0.0f, 1.0f);
		EditorLabels::Help("pivot");
		ImGui::DragFloat2(EditorLabels::Label("position"), &position.x, 1.0f);
		EditorLabels::Help("position");
		ImGui::DragFloat2(EditorLabels::Label("size"), &size.x, 1.0f);
		EditorLabels::Help("size");
		ImGui::DragFloat2(EditorLabels::Label("scale"), &scale.x, 0.01f);
		EditorLabels::Help("scale");
		ImGui::DragFloat(EditorLabels::Label("opacity"), &opacity, 0.01f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("opacity");
		ImGui::DragInt(EditorLabels::Label("order"), &order);
		EditorLabels::Help("order");
		ImGui::Checkbox(EditorLabels::Label("visible"), &visible);
		EditorLabels::Help("visible");

		// --- 3D の点に置く（使うときだけ点と付いていく物の欄を出す） ---
		ImGui::Checkbox(EditorLabels::Label("worldAnchor"), &worldAnchor);
		EditorLabels::Help("worldAnchor");
		if (worldAnchor) {
			ImGui::DragFloat3(EditorLabels::Label("worldPoint"), &worldPoint.x, 0.01f);
			EditorLabels::Help("worldPoint");
			std::array<char, 128> buffer{};
			worldFollow.copy(buffer.data(), buffer.size() - 1);
			if (ImGui::InputText(EditorLabels::Label("worldFollow"), buffer.data(), buffer.size())) {
				worldFollow = buffer.data();
			}
			EditorLabels::Help("worldFollow");
		}
#endif
	}

	//=============================================================================
	// Image 部品
	//=============================================================================


	// ===== JSON から読む =====
	void ImageComponent::Load(const json& j) {
		texture = j.value("texture", texture);
		color = ReadVector4(j, "color", color);
		// fill と slice は一部のキーだけ書いてもよい（C# から amount だけ変える）
		if (j.contains("fill") && j["fill"].is_object()) {
			const json& f = j["fill"];
			fill.amount = f.value("amount", fill.amount);
			fill.method = f.value("method", fill.method);
			fill.origin = f.value("origin", fill.origin);
		}
		if (j.contains("slice") && j["slice"].is_object()) {
			const json& s = j["slice"];
			slice = { s.value("left", slice.x), s.value("right", slice.y), s.value("top", slice.z), s.value("bottom", slice.w) };
		}
	}

	// ===== JSON に書く =====
	json ImageComponent::Save() const {
		return {
			{ "texture", texture },
			{ "color", Write(color) },
			{ "fill", { { "amount", fill.amount }, { "method", fill.method }, { "origin", fill.origin } } },
			{ "slice", { { "left", slice.x }, { "right", slice.y }, { "top", slice.z }, { "bottom", slice.w } } },
		};
	}

	//=============================================================================
	// Button 部品
	//=============================================================================


	// ===== 今の状態の色 =====
	const Vector4& ButtonComponent::CurrentColor() const {
		switch (runtime.state) {
		case State::Hover: return hoverColor;
		case State::Pressed: return pressedColor;
		case State::Disabled: return disabledColor;
		case State::Selected: return selectedColor;
		default: return normalColor;
		}
	}

	// ===== JSON から読む =====
	void ButtonComponent::Load(const json& j) {
		action = j.value("action", action);
		interactable = j.value("interactable", interactable);
		normalColor = ReadVector4(j, "normalColor", normalColor);
		hoverColor = ReadVector4(j, "hoverColor", hoverColor);
		pressedColor = ReadVector4(j, "pressedColor", pressedColor);
		disabledColor = ReadVector4(j, "disabledColor", disabledColor);
		selectedColor = ReadVector4(j, "selectedColor", selectedColor);
		selectFirst = j.value("selectFirst", selectFirst);
	}

	// ===== JSON に書く =====
	json ButtonComponent::Save() const {
		return {
			{ "action", action },
			{ "interactable", interactable },
			{ "normalColor", Write(normalColor) },
			{ "hoverColor", Write(hoverColor) },
			{ "pressedColor", Write(pressedColor) },
			{ "disabledColor", Write(disabledColor) },
			{ "selectedColor", Write(selectedColor) },
			{ "selectFirst", selectFirst },
		};
	}

	//=============================================================================
	// Label 部品
	//=============================================================================


	// ===== JSON から読む =====
	void LabelComponent::Load(const json& j) {
		text = j.value("text", text);
		font = j.value("font", font);
		fontSize = j.value("fontSize", fontSize);
		weight = j.value("weight", weight);
		color = ReadVector4(j, "color", color);
		align = j.value("align", align);
		verticalAlign = j.value("verticalAlign", verticalAlign);
		shadow = ReadVector2(j, "shadow", shadow);
		shadowColor = ReadVector4(j, "shadowColor", shadowColor);
	}

	// ===== JSON に書く =====
	json LabelComponent::Save() const {
		return {
			{ "text", text },
			{ "font", font },
			{ "fontSize", fontSize },
			{ "weight", weight },
			{ "color", Write(color) },
			{ "align", align },
			{ "verticalAlign", verticalAlign },
			{ "shadow", Write(shadow) },
			{ "shadowColor", Write(shadowColor) },
		};
	}
}
