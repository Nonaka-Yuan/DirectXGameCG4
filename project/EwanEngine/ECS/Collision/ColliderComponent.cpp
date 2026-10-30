#include "ColliderComponent.h"
#include "Math/JsonConverter.h"
#include <sstream>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;

namespace EwanEngine {

	namespace {
		constexpr const char* kShapeNames[] = { "sphere", "capsule", "aabb", "obb" };

		/// <summary>"Enemy, Wall" → {"Enemy", "Wall"}（インスペクタで1行に書けるように）</summary>
		std::vector<std::string> SplitList(const std::string& text) {
			std::vector<std::string> result;
			std::stringstream stream(text);
			std::string item;
			while (std::getline(stream, item, ',')) {
				const size_t begin = item.find_first_not_of(" \t");
				const size_t end = item.find_last_not_of(" \t");
				if (begin != std::string::npos) { result.push_back(item.substr(begin, end - begin + 1)); }
			}
			return result;
		}

		std::string JoinList(const std::vector<std::string>& items) {
			std::string text;
			for (const std::string& item : items) {
				if (!text.empty()) { text += ", "; }
				text += item;
			}
			return text;
		}
	}

	const char* ColliderComponent::ToString(ShapeType type) { return kShapeNames[static_cast<int>(type)]; }

	bool ColliderComponent::FromString(const std::string& name, ShapeType& out) {
		for (int i = 0; i < 4; ++i) {
			if (name == kShapeNames[i]) { out = static_cast<ShapeType>(i); return true; }
		}
		return false;
	}

	bool ColliderComponent::Hits(const std::string& otherLayer) const {
		for (const std::string& h : hits) {
			if (h == "*" || h == otherLayer) { return true; }
		}
		return false;
	}

	void ColliderComponent::Load(const json& j) {
		if (j.contains("shape") && j["shape"].is_string()) {
			const std::string name = j["shape"].get<std::string>();
			if (FromString(name, shape)) {
				runtime.unknownShape.clear();
			} else {
				// 打ち間違いで黙って球になると気づけないので、CollisionSystem が問題として報告する
				runtime.unknownShape = name;
				runtime.reported = false;
			}
		}
		center = ReadVector3(j, "center", center);
		radius = j.value("radius", radius);
		height = j.value("height", height);
		size = ReadVector3(j, "size", size);
		layer = j.value("layer", layer);
		if (j.contains("hits")) {
			const json& list = j["hits"];
			if (list.is_array()) {
				hits.clear();
				for (const json& item : list) {
					if (item.is_string()) { hits.push_back(item.get<std::string>()); }
				}
			} else if (list.is_string()) {
				hits = SplitList(list.get<std::string>()); // "Enemy, Wall" と1つの文字列で書いてもよい
			}
		}
		solid = j.value("solid", solid);
		movable = j.value("movable", movable);
		sweep = j.value("sweep", sweep);
		enabled = j.value("enabled", enabled);
	}

	json ColliderComponent::Save() const {
		json j;
		j["shape"] = runtime.unknownShape.empty() ? ToString(shape) : runtime.unknownShape; // 知らない名前は消さずに書き戻す
		j["center"] = WriteVector3(center);
		if (shape == ShapeType::Sphere || shape == ShapeType::Capsule) { j["radius"] = radius; }
		if (shape == ShapeType::Capsule) { j["height"] = height; }
		if (shape == ShapeType::Aabb || shape == ShapeType::Obb) { j["size"] = WriteVector3(size); }
		j["layer"] = layer;
		j["hits"] = hits;
		j["solid"] = solid;
		if (solid) { j["movable"] = movable; }
		if (shape == ShapeType::Sphere) { j["sweep"] = sweep; }
		j["enabled"] = enabled;
		return j;
	}

	void ColliderComponent::Inspect() {
#ifdef USE_IMGUI
		int current = static_cast<int>(shape);
		if (ImGui::Combo("Shape", &current, kShapeNames, 4)) {
			shape = static_cast<ShapeType>(current);
			runtime.unknownShape.clear();
		}
		if (!runtime.unknownShape.empty()) {
			ImGui::TextColored({ 1.0f, 0.4f, 0.3f, 1.0f }, "unknown shape \"%s\" (used as %s)", runtime.unknownShape.c_str(), ToString(shape));
		}
		ImGui::DragFloat3("Center", &center.x, 0.01f);
		if (shape == ShapeType::Sphere || shape == ShapeType::Capsule) {
			ImGui::DragFloat("Radius", &radius, 0.01f, 0.0f, 1000.0f);
		}
		if (shape == ShapeType::Capsule) {
			ImGui::DragFloat("Height", &height, 0.01f, 0.0f, 1000.0f);
		}
		if (shape == ShapeType::Aabb || shape == ShapeType::Obb) {
			ImGui::DragFloat3("Size", &size.x, 0.01f, 0.0f, 1000.0f);
		}

		char buffer[128] = {};
		layer.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText("Layer", buffer, sizeof(buffer))) { layer = buffer; }

		char list[256] = {};
		JoinList(hits).copy(list, sizeof(list) - 1);
		if (ImGui::InputText("Hits (comma)", list, sizeof(list))) { hits = SplitList(list); }

		ImGui::Checkbox("Solid", &solid);
		if (solid) {
			ImGui::SameLine();
			ImGui::Checkbox("Movable", &movable);
		}
		if (shape == ShapeType::Sphere) { ImGui::Checkbox("Sweep", &sweep); }
		ImGui::Checkbox("Enabled", &enabled);

		// 今の当たり（実行時だけ。保存されない）
		if (!runtime.hits.empty()) {
			ImGui::TextDisabled("hits this frame: %d", static_cast<int>(runtime.hits.size()));
			for (const ColliderHit& hit : runtime.hits) {
				static constexpr const char* kPhase[] = { "enter", "stay", "exit" };
				ImGui::TextDisabled("  #%llu %s depth %.3f", static_cast<unsigned long long>(hit.other), kPhase[static_cast<int>(hit.phase)], hit.depth);
			}
		}
#endif
	}
}
