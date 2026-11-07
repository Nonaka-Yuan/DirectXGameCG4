#include "ColliderComponent.h"
#include "ECS/EditorLabels.h"
#include "Math/JsonConverter.h"
#include <algorithm>
#include <cmath>
#include <sstream>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;

namespace EwanEngine {

	namespace {
		constexpr const char* kShapeNames[] = { "sphere", "capsule", "aabb", "obb" };

		float LengthOf(const MyMath::Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

		std::string JoinList(const std::vector<std::string>& items) {
			std::string text;
			for (const std::string& item : items) {
				if (!text.empty()) { text += ", "; }
				text += item;
			}
			return text;
		}
	}

	std::vector<std::string> ColliderComponent::SplitLayers(const std::string& text) {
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

	Physics::Shape ColliderComponent::BuildWorldShape(const MyMath::Matrix4x4& world) const {
		using MyMath::Vector3;
		const auto& m = world.m;
		const Vector3 axisX = { m[0][0], m[0][1], m[0][2] };
		const Vector3 axisY = { m[1][0], m[1][1], m[1][2] };
		const Vector3 axisZ = { m[2][0], m[2][1], m[2][2] };
		const Vector3 scale = { LengthOf(axisX), LengthOf(axisY), LengthOf(axisZ) };
		const Vector3 origin = { m[3][0], m[3][1], m[3][2] };
		const Vector3 middle = origin + axisX * center.x + axisY * center.y + axisZ * center.z;
		auto unit = [](const Vector3& v, float length, const Vector3& fallback) { return length > 1e-6f ? v / length : fallback; };

		Physics::Shape result;
		switch (shape) {
		case ShapeType::Sphere:
			result.kind = Physics::Shape::Kind::Capsule;
			result.radius = radius * (std::max)({ scale.x, scale.y, scale.z });
			result.a = result.b = middle;
			break;
		case ShapeType::Capsule: {
			// ローカルの Y に立つ。太さは X と Z の大きさの大きいほう、長さは Y の大きさに付いていく
			result.kind = Physics::Shape::Kind::Capsule;
			result.radius = radius * (std::max)(scale.x, scale.z);
			const float halfSegment = (std::max)(0.0f, height * scale.y * 0.5f - result.radius);
			const Vector3 up = unit(axisY, scale.y, { 0.0f, 1.0f, 0.0f });
			result.a = middle - up * halfSegment;
			result.b = middle + up * halfSegment;
			break;
		}
		case ShapeType::Aabb:
			// 回らない箱: 向きはワールドの軸のまま。大きさだけ Transform に付いていく
			result.kind = Physics::Shape::Kind::Box;
			result.center = middle;
			result.half = { size.x * scale.x * 0.5f, size.y * scale.y * 0.5f, size.z * scale.z * 0.5f };
			break;
		case ShapeType::Obb:
			result.kind = Physics::Shape::Kind::Box;
			result.center = middle;
			result.axes[0] = unit(axisX, scale.x, { 1.0f, 0.0f, 0.0f });
			result.axes[1] = unit(axisY, scale.y, { 0.0f, 1.0f, 0.0f });
			result.axes[2] = unit(axisZ, scale.z, { 0.0f, 0.0f, 1.0f });
			result.half = { size.x * scale.x * 0.5f, size.y * scale.y * 0.5f, size.z * scale.z * 0.5f };
			break;
		}
		return result;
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
				hits = SplitLayers(list.get<std::string>()); // "Enemy, Wall" と1つの文字列で書いてもよい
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
		if (ImGui::Combo(EditorLabels::Label("shape"), &current, kShapeNames, 4)) {
			shape = static_cast<ShapeType>(current);
			runtime.unknownShape.clear();
		}
		EditorLabels::Help("shape");
		if (!runtime.unknownShape.empty()) {
			ImGui::TextColored({ 1.0f, 0.4f, 0.3f, 1.0f }, "知らない形 \"%s\"（%s として扱っている）", runtime.unknownShape.c_str(), ToString(shape));
		}
		ImGui::DragFloat3(EditorLabels::Label("center"), &center.x, 0.01f);
		EditorLabels::Help("center");
		if (shape == ShapeType::Sphere || shape == ShapeType::Capsule) {
			ImGui::DragFloat(EditorLabels::Label("radius"), &radius, 0.01f, 0.0f, 1000.0f);
			EditorLabels::Help("radius");
		}
		if (shape == ShapeType::Capsule) {
			ImGui::DragFloat(EditorLabels::Label("height"), &height, 0.01f, 0.0f, 1000.0f);
			EditorLabels::Help("height");
		}
		if (shape == ShapeType::Aabb || shape == ShapeType::Obb) {
			ImGui::DragFloat3(EditorLabels::Label("size"), &size.x, 0.01f, 0.0f, 1000.0f);
			EditorLabels::Help("size");
		}

		char buffer[128] = {};
		layer.copy(buffer, sizeof(buffer) - 1);
		if (ImGui::InputText(EditorLabels::Label("layer"), buffer, sizeof(buffer))) { layer = buffer; }
		EditorLabels::Help("layer");

		char list[256] = {};
		JoinList(hits).copy(list, sizeof(list) - 1);
		if (ImGui::InputText(EditorLabels::Label("hits"), list, sizeof(list))) { hits = SplitLayers(list); }
		EditorLabels::Help("hits");

		ImGui::Checkbox(EditorLabels::Label("solid"), &solid);
		EditorLabels::Help("solid");
		if (solid) {
			ImGui::SameLine();
			ImGui::Checkbox(EditorLabels::Label("movable"), &movable);
			EditorLabels::Help("movable");
		}
		if (shape == ShapeType::Sphere) {
			ImGui::Checkbox(EditorLabels::Label("sweep"), &sweep);
			EditorLabels::Help("sweep");
		}
		ImGui::Checkbox(EditorLabels::Label("enabled"), &enabled);
		EditorLabels::Help("enabled");

		// 今の当たり（実行時だけ。保存されない）
		if (!runtime.hits.empty()) {
			ImGui::TextDisabled("この更新の当たり: %d", static_cast<int>(runtime.hits.size()));
			for (const ColliderHit& hit : runtime.hits) {
				static constexpr const char* kPhase[] = { "enter", "stay", "exit" };
				ImGui::TextDisabled("  #%llu %s 深さ %.3f", static_cast<unsigned long long>(hit.other), kPhase[static_cast<int>(hit.phase)], hit.depth);
			}
		}
#endif
	}
}
