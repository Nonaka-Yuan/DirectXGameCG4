#include "Prefab.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "Components.h"
#include "Hierarchy.h"
#include "UI/UIComponents.h"
#include "Registry.h"
#include "SceneSerializer.h"
#include "Base/Logger.h"

using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine::Prefab {

	//=============================================================================
	// 内部の道具（覚えておく中身・違いを取る・重ねる）
	//=============================================================================


	namespace {
		constexpr const char* kFolder = "resources/prefabs/"; // プレハブのファイルを置くフォルダ

		// 読んだプレハブ1つ（ok が false なら読めなかった）
		struct Cached {
			bool ok = false;
			ordered_json data;
		};

		// ===== 読んだプレハブの覚え =====
		/// <summary>名前 → 読んだ中身（読めなかったことも覚える。毎回報告しないように）</summary>
		std::map<std::string, Cached>& Cache() {
			static std::map<std::string, Cached> cache;
			return cache;
		}

		// ===== プレハブの中のエンティティを名前で探す =====
		/// <summary>プレハブの中の、名前が `localName` のエンティティ（無ければ nullptr）</summary>
		const ordered_json* FindLocal(const ordered_json& prefab, const std::string& localName) {
			for (const ordered_json& e : prefab.at("entities")) {
				if (e.value("name", std::string()) == localName) { return &e; }
			}
			return nullptr;
		}

		// ===== 部品の JSON を比べられる形にそろえる =====
		/// <summary>部品の JSON を、その部品に1回読ませて書かせた形にそろえる（書いていない既定値も出る。比べるため）</summary>
		json Normalize(const ComponentRegistry::Info& info, const ordered_json& data) {
			std::unique_ptr<IComponent> component = info.create();
			component->Load(data.is_object() ? json::parse(data.dump()) : json::object());
			json saved = component->Save();
			SceneSerializer::RoundFloats(saved);
			return saved;
		}

		// ===== 文字の配列を読む =====
		std::vector<std::string> ReadNames(const ordered_json& j, const char* key) {
			std::vector<std::string> names;
			if (j.contains(key) && j[key].is_array()) {
				for (const ordered_json& n : j[key]) {
					if (n.is_string()) { names.push_back(n.get<std::string>()); }
				}
			}
			return names;
		}

		// ===== エンティティ1つのプレハブとの違い =====
		/// <summary>
		/// エンティティ1つの「プレハブと違う所」。{ "components": {...}, "removed": [...] }（違いが無ければ空のオブジェクト）
		/// </summary>
		/// <param name="localByName">今の名前 → プレハブの中の名前（子の parent を元の名前に戻して比べる）</param>
		ordered_json Diff(const Entity& entity, const ordered_json& prefabEntity, const std::unordered_map<std::string, std::string>& localByName) {
			const ordered_json prefabComponents = prefabEntity.value("components", ordered_json::object());

			// --- 今ある部品の、プレハブと違うキー ---
			ordered_json components = ordered_json::object();
			for (ComponentTypeId type : entity.GetComponentTypes()) {
				const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
				if (!info) { continue; }
				json current = entity.GetRaw(type)->Save();
				SceneSerializer::RoundFloats(current);
				// 親はプレハブの中の名前に戻す（出すたびに付け直した名前は、違いではない）
				if (current.contains("parent") && current["parent"].is_string()) {
					auto it = localByName.find(current["parent"].get<std::string>());
					if (it != localByName.end()) { current["parent"] = it->second; }
				}
				if (!prefabComponents.contains(info->name)) {
					components[info->name] = ordered_json::parse(current.dump()); // プレハブに無い部品は全部書く
					continue;
				}
				const json base = Normalize(*info, prefabComponents[info->name]);
				ordered_json changed = ordered_json::object();
				for (const auto& [key, value] : current.items()) {
					if (!base.contains(key) || base[key] != value) { changed[key] = ordered_json::parse(value.dump()); }
				}
				if (!changed.empty()) { components[info->name] = std::move(changed); }
			}
			for (const auto& [typeName, data] : entity.GetUnregistered()) {
				if (!prefabComponents.contains(typeName)) { components[typeName] = ordered_json::parse(data.dump()); }
			}
			// --- プレハブにあって、今は外してある部品 ---
			ordered_json removed = ordered_json::array();
			for (const auto& [typeName, data] : prefabComponents.items()) {
				const ComponentRegistry::Info* info = ComponentRegistry::FindByName(typeName);
				const bool has = info ? entity.GetRaw(info->id) != nullptr
					: std::any_of(entity.GetUnregistered().begin(), entity.GetUnregistered().end(), [&](const auto& u) { return u.first == typeName; });
				if (!has) { removed.push_back(typeName); }
			}

			// --- まとめる ---
			ordered_json result = ordered_json::object();
			if (!components.empty()) { result["components"] = std::move(components); }
			if (!removed.empty()) { result["removed"] = std::move(removed); }
			return result;
		}

		// ===== プレハブの部品にシーンの違いを重ねる =====
		/// <summary>プレハブの部品に、シーンに書いた違う所を重ねる（部品ごとに merge patch。プレハブに無い部品は足す）</summary>
		ordered_json Overlay(const ordered_json& base, const ordered_json* overrides) {
			ordered_json merged = base.is_object() ? base : ordered_json::object();
			if (!overrides || !overrides->contains("components") || !(*overrides)["components"].is_object()) { return merged; }
			for (const auto& [typeName, patch] : (*overrides)["components"].items()) {
				// merge_patch: RFC 7386 の形で重ねる（patch にあるキーだけ上書き、null のキーは消す）
				if (merged.contains(typeName) && merged[typeName].is_object() && patch.is_object()) {
					merged[typeName].merge_patch(patch);
				} else {
					merged[typeName] = patch;
				}
			}
			return merged;
		}
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== 名前でプレハブを読む（覚えておく） =====
	const ordered_json* Find(const std::string& name) {
		auto& cache = Cache();
		auto it = cache.find(name);
		if (it == cache.end()) {
			Cached cached;
			const std::string path = kFolder + name + ".json";
			std::ifstream file(path);
			if (!file.is_open()) {
				ReportProblem("[Prefab] not found: " + path);
			} else {
				cached.data = ordered_json::parse(file, nullptr, false);
				const bool shaped = !cached.data.is_discarded() && cached.data.is_object()
					&& cached.data.contains("entities") && cached.data["entities"].is_array() && !cached.data["entities"].empty();
				if (shaped) {
					cached.ok = true;
				} else {
					ReportProblem("[Prefab] " + path + " needs { \"entities\": [ ... ] } with at least one entity");
				}
			}
			it = cache.emplace(name, std::move(cached)).first;
		}
		return it->second.ok ? &it->second.data : nullptr;
	}

	// ===== 覚えた中身を捨てる =====
	void ClearCache() { Cache().clear(); }

	// ===== プレハブの名前の一覧 =====
	std::vector<std::string> List() {
		std::vector<std::string> names;
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(kFolder, ec)) {
			if (entry.path().extension() == ".json") { names.push_back(entry.path().stem().string()); }
		}
		std::sort(names.begin(), names.end());
		return names;
	}

	//=============================================================================
	// 出す・消す
	//=============================================================================


	// ===== 重ならない名前を付ける =====
	std::string UniqueName(const World& world, const std::string& base) {
		if (!world.FindByName(base)) { return base; }
		for (int n = 2;; ++n) {
			std::string name = base + "#" + std::to_string(n);
			if (!world.FindByName(name)) { return name; }
		}
	}

	// ===== プレハブを World に出す =====
	Entity* Instantiate(World& world, const std::string& prefab, const SpawnOptions& options) {
		const ordered_json* data = Find(prefab);
		if (!data) { return nullptr; }

		// --- 親から順に作る ---
		// 作りながら名前を決める（作ったものも World に入るので、同じ回の中でも重ならない）
		std::unordered_map<std::string, std::string> nameByLocal;
		std::vector<Entity*> created;
		Entity* root = nullptr;
		const ordered_json& entities = (*data)["entities"];
		for (const ordered_json& e : entities) {
			if (!e.is_object()) { continue; }
			const std::string local = e.value("name", std::string("Entity"));
			if (e.contains("prefab")) {
				ReportProblem("[Prefab] " + prefab + ": prefab inside a prefab is not supported yet (" + local + ")");
			}
			const bool isRoot = root == nullptr;
			const std::string name = isRoot && !options.rootName.empty() ? options.rootName : UniqueName(world, local);
			Entity& entity = world.Create(name);
			nameByLocal[local] = name;

			// シーンに書いた違う所: 親は直下、子は "children" の中のプレハブの名前で
			const ordered_json* overrides = nullptr;
			ordered_json childOverrides;
			if (options.overrides) {
				if (isRoot) {
					overrides = options.overrides;
				} else if (options.overrides->contains("children") && (*options.overrides)["children"].contains(local)) {
					childOverrides = (*options.overrides)["children"][local];
					overrides = &childOverrides;
				}
			}
			const ordered_json components = Overlay(e.value("components", ordered_json::object()), overrides);
			SceneSerializer::LoadComponents(entity, components, overrides ? ReadNames(*overrides, "removed") : std::vector<std::string>{});

			if (isRoot) { root = &entity; }
			entity.SetPrefabLink({ prefab, local, root->GetId() });
			created.push_back(&entity);
		}
		if (!root) { return nullptr; }

		// --- 子の parent を、付け直した名前に ---
		for (Entity* entity : created) {
			if (TransformComponent* t = entity->Get<TransformComponent>()) {
				auto it = nameByLocal.find(t->parent);
				if (!t->parent.empty() && it != nameByLocal.end()) { t->parent = it->second; }
			}
			// UI の親も同じ（UIRect の parent）
			if (UIRectComponent* r = entity->Get<UIRectComponent>()) {
				auto it = nameByLocal.find(r->parent);
				if (!r->parent.empty() && it != nameByLocal.end()) { r->parent = it->second; }
			}
		}
		// --- 出す場所（親だけ） ---
		if (options.position || options.rotation) {
			TransformComponent& t = root->Has<TransformComponent>() ? *root->Get<TransformComponent>() : root->Add<TransformComponent>();
			if (options.position) { t.position = *options.position; }
			if (options.rotation) { t.rotation = *options.rotation; }
		}
		return root;
	}

	// ===== 子とプレハブの部品もまとめて消す（予約） =====
	void DestroyTree(World& world, EntityId id) {
		Entity* target = world.Find(id);
		if (!target) { return; }
		// 名前で親を指しているので、名前の集まりを広げていく（親 → 子 → 孫）
		std::unordered_set<std::string> names = { target->GetName() };
		std::unordered_set<EntityId> doomed = { id };
		bool grew = true;
		while (grew) {
			grew = false;
			for (const auto& entity : world.GetEntities()) {
				if (doomed.contains(entity->GetId())) { continue; }
				const std::string& parent = Hierarchy::ParentName(*entity);
				const bool childOfDoomed = !parent.empty() && names.contains(parent);
				const bool partOfInstance = entity->IsPrefabChild() && entity->GetPrefabLink().root == id;
				if (childOfDoomed || partOfInstance) {
					doomed.insert(entity->GetId());
					names.insert(entity->GetName());
					grew = true;
				}
			}
		}
		for (EntityId e : doomed) { world.Destroy(e); }
	}

	//=============================================================================
	// 保存
	//=============================================================================


	// ===== 置いてある物をプレハブのファイルに書き出す =====
	std::string SaveAsPrefab(World& world, Entity& root) {
		// --- ファイルの名前を決める ---
		// ファイルの名前: "Shot#2" → "Shot"。ファイル名に使えない字は _ に
		std::string base = root.GetName();
		if (const size_t hash = base.find('#'); hash != std::string::npos && hash > 0) { base.resize(hash); }
		for (char& c : base) {
			if (std::string_view("\\/:*?\"<>| ").find(c) != std::string_view::npos) { c = '_'; }
		}
		if (base.empty()) { base = "Prefab"; }
		std::error_code ec;
		std::filesystem::create_directories(kFolder, ec);
		std::string name = base;
		for (int n = 2; std::filesystem::exists(kFolder + name + ".json", ec); ++n) { name = base + "_" + std::to_string(n); }

		// --- 木の中身を JSON にする ---
		const std::vector<Entity*> tree = Hierarchy::CollectTree(world, root);
		ordered_json entities = ordered_json::array();
		for (Entity* entity : tree) {
			ordered_json components = ordered_json::object();
			for (ComponentTypeId type : entity->GetComponentTypes()) {
				const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
				if (!info) { continue; }
				json saved = entity->GetRaw(type)->Save();
				SceneSerializer::RoundFloats(saved);
				// 親の外を指す parent は持ち込まない（プレハブの親は、置いた先で決まる）
				if (entity == &root && (info->name == "Transform" || info->name == "UIRect")) { saved.erase("parent"); }
				components[info->name] = ordered_json::parse(saved.dump());
			}
			for (const auto& [typeName, data] : entity->GetUnregistered()) {
				if (!components.contains(typeName)) { components[typeName] = ordered_json::parse(data.dump()); }
			}
			entities.push_back({ { "name", entity->GetName() }, { "components", std::move(components) } });
		}

		// --- ファイルに書く ---
		const std::string path = kFolder + name + ".json";
		std::ofstream file(path);
		if (!file.is_open()) {
			ReportProblem("[Prefab] cannot write " + path);
			return {};
		}
		file << SceneSerializer::ToText(ordered_json{ { "entities", std::move(entities) } });
		file.close();

		// --- 置いてあったものを、書いたプレハブにつなぐ（プレハブの中の名前は今の名前） ---
		Cache().erase(name);
		for (Entity* entity : tree) {
			entity->SetPrefabLink({ name, entity->GetName(), root.GetId() });
		}
		Log("[Prefab] saved " + path + " (" + std::to_string(tree.size()) + " entities)\n");
		return name;
	}

	// ===== シーンに置いたプレハブを「違う所」だけで書く =====
	ordered_json SaveInstance(const World& world, const Entity& root) {
		const std::string& prefab = root.GetPrefabLink().prefab;
		ordered_json e;
		e["name"] = root.GetName();
		e["prefab"] = prefab;

		const ordered_json* data = Find(prefab);
		if (!data) {
			// プレハブが読めない: 違いが取れないので、今の部品を全部書いておく（ファイルが戻れば上書きとして効く）
			ordered_json components = ordered_json::object();
			for (ComponentTypeId type : root.GetComponentTypes()) {
				if (const ComponentRegistry::Info* info = ComponentRegistry::FindById(type)) {
					json saved = root.GetRaw(type)->Save();
					SceneSerializer::RoundFloats(saved);
					components[info->name] = ordered_json::parse(saved.dump());
				}
			}
			e["components"] = std::move(components);
			return e;
		}

		// --- 同じインスタンスの今の名前 → プレハブの中の名前 ---
		std::unordered_map<std::string, std::string> localByName;
		std::vector<const Entity*> children;
		for (const auto& entity : world.GetEntities()) {
			const Entity::PrefabLink& link = entity->GetPrefabLink();
			if (link.prefab.empty() || link.root != root.GetId()) { continue; }
			localByName[entity->GetName()] = link.localName;
			if (entity.get() != &root) { children.push_back(entity.get()); }
		}

		// --- 親と子の違いを取る ---
		if (const ordered_json* prefabRoot = FindLocal(*data, root.GetPrefabLink().localName)) {
			const ordered_json diff = Diff(root, *prefabRoot, localByName);
			for (const auto& [key, value] : diff.items()) { e[key] = value; }
		}
		ordered_json childDiffs = ordered_json::object();
		for (const Entity* child : children) {
			const ordered_json* prefabChild = FindLocal(*data, child->GetPrefabLink().localName);
			if (!prefabChild) { continue; }
			ordered_json diff = Diff(*child, *prefabChild, localByName);
			if (!diff.empty()) { childDiffs[child->GetPrefabLink().localName] = std::move(diff); }
		}
		if (!childDiffs.empty()) { e["children"] = std::move(childDiffs); }
		return e;
	}
}
