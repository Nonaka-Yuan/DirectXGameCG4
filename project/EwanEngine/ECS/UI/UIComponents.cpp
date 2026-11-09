#include "UIComponents.h"

using nlohmann::json;
using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {
		Vector2 ReadVector2(const json& j, const char* key, const Vector2& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 2) { return fallback; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>() };
		}

		Vector4 ReadVector4(const json& j, const char* key, const Vector4& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 4) { return fallback; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>(), a[2].get<float>(), a[3].get<float>() };
		}

		json Write(const Vector2& v) { return json::array({ v.x, v.y }); }
		json Write(const Vector4& v) { return json::array({ v.x, v.y, v.z, v.w }); }
	}

	// ---------------- UIRect ----------------

	void UIRectComponent::Load(const json& j) {
		parent = j.value("parent", parent);
		// 前の形（1点の anchor）は、伸びない点として読む
		if (j.contains("anchor")) { anchorMin = anchorMax = ReadVector2(j, "anchor", anchorMin); }
		anchorMin = ReadVector2(j, "anchorMin", anchorMin);
		anchorMax = ReadVector2(j, "anchorMax", anchorMax);
		position = ReadVector2(j, "position", position);
		size = ReadVector2(j, "size", size);
		pivot = ReadVector2(j, "pivot", pivot);
		order = j.value("order", order);
		visible = j.value("visible", visible);
	}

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
		return j;
	}

	// ---------------- Image ----------------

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

	json ImageComponent::Save() const {
		return {
			{ "texture", texture },
			{ "color", Write(color) },
			{ "fill", { { "amount", fill.amount }, { "method", fill.method }, { "origin", fill.origin } } },
			{ "slice", { { "left", slice.x }, { "right", slice.y }, { "top", slice.z }, { "bottom", slice.w } } },
		};
	}

	// ---------------- Button ----------------

	const Vector4& ButtonComponent::CurrentColor() const {
		switch (runtime.state) {
		case State::Hover: return hoverColor;
		case State::Pressed: return pressedColor;
		case State::Disabled: return disabledColor;
		default: return normalColor;
		}
	}

	void ButtonComponent::Load(const json& j) {
		action = j.value("action", action);
		interactable = j.value("interactable", interactable);
		normalColor = ReadVector4(j, "normalColor", normalColor);
		hoverColor = ReadVector4(j, "hoverColor", hoverColor);
		pressedColor = ReadVector4(j, "pressedColor", pressedColor);
		disabledColor = ReadVector4(j, "disabledColor", disabledColor);
	}

	json ButtonComponent::Save() const {
		return {
			{ "action", action },
			{ "interactable", interactable },
			{ "normalColor", Write(normalColor) },
			{ "hoverColor", Write(hoverColor) },
			{ "pressedColor", Write(pressedColor) },
			{ "disabledColor", Write(disabledColor) },
		};
	}

	// ---------------- Label ----------------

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
