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
		anchor = ReadVector2(j, "anchor", anchor);
		position = ReadVector2(j, "position", position);
		size = ReadVector2(j, "size", size);
		pivot = ReadVector2(j, "pivot", pivot);
		order = j.value("order", order);
		visible = j.value("visible", visible);
	}

	json UIRectComponent::Save() const {
		return {
			{ "anchor", Write(anchor) },
			{ "position", Write(position) },
			{ "size", Write(size) },
			{ "pivot", Write(pivot) },
			{ "order", order },
			{ "visible", visible },
		};
	}

	// ---------------- Image ----------------

	void ImageComponent::Load(const json& j) {
		texture = j.value("texture", texture);
		color = ReadVector4(j, "color", color);
	}

	json ImageComponent::Save() const {
		return { { "texture", texture }, { "color", Write(color) } };
	}

	// ---------------- Label ----------------

	void LabelComponent::Load(const json& j) {
		text = j.value("text", text);
		font = j.value("font", font);
		fontSize = j.value("fontSize", fontSize);
		weight = j.value("weight", weight);
		color = ReadVector4(j, "color", color);
		align = j.value("align", align);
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
			{ "shadow", Write(shadow) },
			{ "shadowColor", Write(shadowColor) },
		};
	}
}
