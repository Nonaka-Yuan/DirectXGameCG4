#include "ColliderComponent.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <set>
#include <sstream>

#include "ColliderGizmo.h"
#include "ECS/EditorLabels.h"
#include "ECS/InspectContext.h"
#include "ECS/Prefab.h"
#include "ECS/Registry.h"
#include "ECS/World.h"
#include "Math/JsonConverter.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		/// <summary>ShapeType の並びと同じ順の名前</summary>
		constexpr std::array kShapeNames = { "sphere", "capsule", "aabb", "obb" };

		// ===== ベクトルの長さ =====
		float LengthOf(const MyMath::Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

		// ===== 名前を「, 」でつなぐ =====
		std::string JoinList(const std::vector<std::string>& items) {
			std::string text;
			for (const std::string& item : items) {
				if (!text.empty()) { text += ", "; }
				text += item;
			}
			return text;
		}

		// ===== 名前が一覧にあるか =====
		bool Contains(const std::vector<std::string>& items, const std::string& item) {
			return std::find(items.begin(), items.end(), item) != items.end();
		}

		// ===== その名前の部品が付いているか =====
		/// <summary>名前で引く（Collider は動かす部品のヘッダを知らなくてよいように）</summary>
		bool HasComponentNamed(const Entity& entity, const char* name) {
			const ComponentRegistry::Info* info = ComponentRegistry::FindByName(name);
			return info && entity.GetRaw(info->id);
		}

		/// <summary>プレハブの中の Collider のレイヤー。ファイルを読むので、一覧を開いたときに作り直す</summary>
		std::vector<std::string> prefabLayers;
		bool prefabLayersLoaded = false;

		// ===== プレハブの中のレイヤーを集め直す =====
		void RefreshPrefabLayers() {
			prefabLayers.clear();
			for (const std::string& name : Prefab::List()) {
				const nlohmann::ordered_json* data = Prefab::Find(name);
				if (!data || !data->contains("entities") || !(*data)["entities"].is_array()) { continue; }
				for (const auto& entity : (*data)["entities"]) {
					if (!entity.is_object() || !entity.contains("components")) { continue; }
					const auto& components = entity["components"];
					if (!components.is_object() || !components.contains("Collider")) { continue; }
					const auto& collider = components["Collider"];
					prefabLayers.push_back(collider.is_object() && collider.contains("layer") && collider["layer"].is_string()
						? collider["layer"].get<std::string>() : std::string("Default"));
				}
			}
			prefabLayersLoaded = true;
		}

		// ===== ImGui の欄の名前の見える所 =====
		/// <summary>"レイヤー###layer" の見える所だけ</summary>
		std::string VisiblePart(const char* label) {
			// strstr は "##" が最初に出てくる所を指す（無ければ nullptr）
			const char* hidden = std::strstr(label, "##");
			return hidden ? std::string(label, hidden) : std::string(label);
		}
	}

	//=============================================================================
	// レイヤーの名前・エディタで付けたとき
	//=============================================================================


	// ===== シーンとプレハブにあるレイヤーの名前 =====
	std::vector<std::string> ColliderComponent::KnownLayers() {
		if (!prefabLayersLoaded) { RefreshPrefabLayers(); }
		std::set<std::string> names(prefabLayers.begin(), prefabLayers.end());
		if (World* world = InspectContext::world) {
			world->ForEach<ColliderComponent>([&](Entity&, ColliderComponent& collider) {
				if (!collider.layer.empty()) { names.insert(collider.layer); }
			});
		}
		return { names.begin(), names.end() };
	}

	// ===== エディタで付けたときの初めの値 =====
	void ColliderComponent::OnAddedInEditor(const Entity& entity) {
		// 人が付けるときは「ぶつかる物」がほとんど。当たりだけの物（弾・拾い物）は、あとで押し離すを外す
		solid = true;
		// 動かす部品が付いていれば押される側、無ければ壁・床（動かない）
		movable = HasComponentNamed(entity, "CharacterBody") || HasComponentNamed(entity, "CommandMove");
		if (HasComponentNamed(entity, "CharacterBody")) {
			// 人の体。足元が Transform の位置になるように、中心を高さの半分だけ上げる
			shape = ShapeType::Capsule;
			radius = 0.4f;
			height = 2.0f;
			center = { 0.0f, height * 0.5f, 0.0f };
		} else {
			// engine:cube と同じ大きさの、一緒に回る箱
			shape = ShapeType::Obb;
			size = { 1.0f, 1.0f, 1.0f };
		}
	}

	// ===== 「,」で区切った名前を分ける =====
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

	//=============================================================================
	// 形と当たる相手
	//=============================================================================


	// ===== ワールドの形を作る =====
	Physics::Shape ColliderComponent::BuildWorldShape(const MyMath::Matrix4x4& world) const {
		// --- 行列から軸・大きさ・中心を取る ---
		// 行ベクトルの流儀なので、1〜3 行目が大きさの掛かったローカルの X / Y / Z 軸、4 行目が位置
		using MyMath::Vector3;
		const auto& m = world.m;
		const Vector3 axisX = { m[0][0], m[0][1], m[0][2] };
		const Vector3 axisY = { m[1][0], m[1][1], m[1][2] };
		const Vector3 axisZ = { m[2][0], m[2][1], m[2][2] };
		const Vector3 scale = { LengthOf(axisX), LengthOf(axisY), LengthOf(axisZ) };
		const Vector3 origin = { m[3][0], m[3][1], m[3][2] };
		const Vector3 middle = origin + axisX * center.x + axisY * center.y + axisZ * center.z;
		auto unit = [](const Vector3& v, float length, const Vector3& fallback) { return length > 1e-6f ? v / length : fallback; };

		// --- 形ごとに作る ---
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

	// ===== 形の種類を名前に =====
	const char* ColliderComponent::ToString(ShapeType type) { return kShapeNames[static_cast<int>(type)]; }

	// ===== 名前から形の種類に =====
	bool ColliderComponent::FromString(const std::string& name, ShapeType& out) {
		for (int i = 0; i < static_cast<int>(kShapeNames.size()); ++i) {
			if (name == kShapeNames[i]) { out = static_cast<ShapeType>(i); return true; }
		}
		return false;
	}

	// ===== そのレイヤーに当たるか =====
	bool ColliderComponent::Hits(const std::string& otherLayer) const {
		for (const std::string& h : hits) {
			if (h == "*" || h == otherLayer) { return true; }
		}
		return false;
	}

	//=============================================================================
	// 保存・読み込み
	//=============================================================================


	// ===== JSON から読む =====
	void ColliderComponent::Load(const json& j) {
		// --- 形 ---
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

		// --- レイヤーと当たる相手 ---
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

		// --- 押し離す・有効 ---
		solid = j.value("solid", solid);
		movable = j.value("movable", movable);
		sweep = j.value("sweep", sweep);
		enabled = j.value("enabled", enabled);
	}

	// ===== JSON に書く =====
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

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== Inspector の欄 =====
	void ColliderComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 全部の形を線で見る切り替え ---
		// 選んでいる物の形はいつも線で出る。これはシーンの全部を出す切り替え（Hierarchy の「当たり判定」と同じ値）
		ImGui::Checkbox("全部の当たり判定を見せる", &ColliderGizmoSystem::visible);
		ImGui::SetItemTooltip("選んでいる物の形は、これが無くても線で出ます。\n入れると、シーンの全部の形を出します（Hierarchy の「当たり判定」と同じ切り替え）。\n赤 = 触れている、緑 = 押し離す、水色 = 当たりだけ");

		// --- 形と大きさ ---
		int current = static_cast<int>(shape);
		if (ImGui::Combo(EditorLabels::Label("shape"), &current, kShapeNames.data(), static_cast<int>(kShapeNames.size()))) {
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

		// --- レイヤー: 打つか、シーンとプレハブに出てくる名前から選ぶ ---
		const std::vector<std::string> known = KnownLayers();
		const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
		ImGui::BeginGroup();
		std::array<char, 128> buffer = {};
		layer.copy(buffer.data(), buffer.size() - 1);
		ImGui::SetNextItemWidth((std::max)(ImGui::CalcItemWidth() - ImGui::GetFrameHeight() - spacing, 40.0f));
		if (ImGui::InputText("##layer", buffer.data(), buffer.size())) { layer = buffer.data(); }
		ImGui::SameLine(0.0f, spacing);
		if (ImGui::BeginCombo("##layerList", nullptr, ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft | ImGuiComboFlags_HeightLarge)) {
			if (ImGui::IsWindowAppearing()) { RefreshPrefabLayers(); }
			for (const std::string& name : known) {
				if (ImGui::Selectable(name.c_str(), name == layer)) { layer = name; }
			}
			if (known.empty()) { ImGui::TextDisabled("（まだどこにもレイヤーが無い。左に打つ）"); }
			ImGui::EndCombo();
		}
		ImGui::SameLine(0.0f, spacing);
		ImGui::TextUnformatted(VisiblePart(EditorLabels::Label("layer")).c_str());
		ImGui::EndGroup();
		EditorLabels::Help("layer");

		// --- 当たる相手: 一覧のチェックで選ぶ（無い名前は下の欄に打って足す） ---
		const std::string preview = hits.empty() ? std::string("（なし）") : JoinList(hits);
		if (ImGui::BeginCombo(EditorLabels::Label("hits"), preview.c_str(), ImGuiComboFlags_HeightLarge)) {
			if (ImGui::IsWindowAppearing()) { RefreshPrefabLayers(); }
			auto toggle = [&](const std::string& name, bool on) {
				if (on && !Contains(hits, name)) { hits.push_back(name); }
				if (!on) { std::erase(hits, name); } // erase は同じ値の要素を全部取り除く
			};
			bool all = Contains(hits, "*");
			if (ImGui::Checkbox("* （全部）", &all)) { toggle("*", all); }
			ImGui::Separator();
			int id = 0;
			for (const std::string& name : known) {
				ImGui::PushID(id++);
				bool on = Contains(hits, name);
				if (ImGui::Checkbox(name.c_str(), &on)) { toggle(name, on); }
				if (name == layer) { ImGui::SameLine(); ImGui::TextDisabled("（自分のレイヤー）"); }
				ImGui::PopID();
			}
			// 書いてあるのに、シーンにもプレハブにも無い名前（打ち間違い・まだ置いていない物）
			for (const std::string& name : std::vector<std::string>(hits)) {
				if (name == "*" || Contains(known, name)) { continue; }
				ImGui::PushID(id++);
				bool on = true;
				if (ImGui::Checkbox(name.c_str(), &on)) { toggle(name, on); }
				ImGui::SameLine();
				ImGui::TextColored({ 1.0f, 0.6f, 0.3f, 1.0f }, "（シーンにもプレハブにも無い）");
				ImGui::PopID();
			}
			ImGui::Separator();
			static std::array<char, 64> newLayer = {};
			ImGui::SetNextItemWidth(220.0f);
			if (ImGui::InputTextWithHint("##newHit", "ほかの名前を打って Enter", newLayer.data(), newLayer.size(), ImGuiInputTextFlags_EnterReturnsTrue)) {
				for (const std::string& name : SplitLayers(newLayer.data())) { toggle(name, true); }
				newLayer[0] = '\0';
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("hits");
		for (const std::string& name : hits) {
			if (name != "*" && !Contains(known, name)) {
				EditorLabels::Warning("当たる相手の \"%s\" は、シーンにもプレハブにも無い", name.c_str());
			}
		}

		// --- 押し離す・動かせる・線分・有効 ---
		ImGui::Checkbox(EditorLabels::Label("solid"), &solid);
		EditorLabels::Help("solid");
		if (!solid) {
			ImGui::SameLine();
			ImGui::TextDisabled("（当たりを知るだけ。床・壁にならない）");
		}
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

		// --- 今の当たり（実行時だけ。保存されない） ---
		if (!runtime.hits.empty()) {
			ImGui::TextDisabled("この更新の当たり: %d", static_cast<int>(runtime.hits.size()));
			for (const ColliderHit& hit : runtime.hits) {
				static constexpr std::array kPhase = { "enter", "stay", "exit" };
				ImGui::TextDisabled("  #%llu %s 深さ %.3f", static_cast<unsigned long long>(hit.other), kPhase[static_cast<int>(hit.phase)], hit.depth);
			}
		}
#endif
	}
}
