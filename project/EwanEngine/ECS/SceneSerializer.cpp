#include "SceneSerializer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>

#include "Prefab.h"
#include "Registry.h"
#include "Base/Logger.h"

using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine {

	//=============================================================================
	// 保存の形（小数の丸め・ファイルに書く文字）
	//=============================================================================


	// ===== 小数を有効数字6桁に丸める =====
	/// <summary>
	/// 小数を有効数字6桁に丸めます。float を double で書き出すと 0.3 が 0.30000001192092896 になり、
	/// 手で読み書きする JSON として読めなくなるため（float の精度は7桁弱なので、6桁なら値は変わらない）
	/// </summary>
	void SceneSerializer::RoundFloats(json& j) {
		if (j.is_number_float()) {
			// 6桁の文字にしてから読み戻す（"{:.6g}" は printf の "%.6g" と同じ形）
			const std::string text = std::format("{:.6g}", j.get<double>());
			j = std::strtod(text.c_str(), nullptr);
		} else if (j.is_structured()) {
			for (json& child : j) { RoundFloats(child); }
		}
	}

	namespace {
		// ===== 数・文字・真偽だけの配列か =====
		bool IsScalarArray(const ordered_json& j) {
			if (!j.is_array()) { return false; }
			for (const ordered_json& e : j) {
				if (e.is_structured()) { return false; }
			}
			return true;
		}

		// ===== JSON を手で書いた形の文字にする（入れ子は呼び直す） =====
		void WriteText(const ordered_json& j, int indent, std::string& out) {
			const std::string pad(static_cast<size_t>(indent) * 2, ' ');
			const std::string inner(static_cast<size_t>(indent + 1) * 2, ' ');
			// --- オブジェクト: 1行に1つのキー ---
			if (j.is_object()) {
				if (j.empty()) { out += "{}"; return; }
				out += "{\n";
				size_t i = 0;
				for (const auto& [key, value] : j.items()) {
					out += inner + ordered_json(key).dump() + ": ";
					WriteText(value, indent + 1, out);
					out += (++i < j.size()) ? ",\n" : "\n";
				}
				out += pad + "}";
			} else if (j.is_array()) {
				// --- 配列: 中身が数・文字・真偽だけなら1行、そうでなければ1行に1つ ---
				if (j.empty()) { out += "[]"; return; }
				if (IsScalarArray(j)) {
					// 数・文字・真偽だけなら1行に（位置・色・層の一覧など）
					out += "[ ";
					for (size_t i = 0; i < j.size(); ++i) {
						if (i > 0) { out += ", "; }
						out += j[i].dump();
					}
					out += " ]";
					return;
				}
				out += "[\n";
				for (size_t i = 0; i < j.size(); ++i) {
					out += inner;
					WriteText(j[i], indent + 1, out);
					out += (i + 1 < j.size()) ? ",\n" : "\n";
				}
				out += pad + "]";
			} else {
				// --- 数・文字・真偽 ---
				out += j.dump();
			}
		}
	}

	// ===== ファイルに書く文字 =====
	std::string SceneSerializer::ToText(const ordered_json& j) {
		std::string out;
		WriteText(j, 0, out);
		out += "\n";
		return out;
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== 部品を書いた順に付ける =====
	void SceneSerializer::LoadComponents(Entity& entity, const ordered_json& components, const std::vector<std::string>& skip) {
		if (!components.is_object()) { return; }
		for (const auto& [typeName, ordered] : components.items()) {
			if (std::find(skip.begin(), skip.end(), typeName) != skip.end()) { continue; }
			// 部品の中身は普通の json で渡す（部品の中のキーの並びは意味を持たない）
			const json data = json::parse(ordered.dump());
			const ComponentRegistry::Info* info = ComponentRegistry::FindByName(typeName);
			if (!info) {
				// 中身はそのまま持っておき、保存で書き戻す
				ReportProblem("[ECS] unknown component: " + typeName + " (entity " + entity.GetName() + ")\n");
				entity.GetUnregistered().emplace_back(typeName, data);
				continue;
			}
			std::unique_ptr<IComponent> component = info->create();
			// 中身が {} 以外（null など）だと value() が例外を投げるので、既定値のまま作る
			component->Load(data.is_object() ? data : json::object());
			entity.AddRaw(info->id, std::move(component));
		}
	}

	// ===== シーンのファイルを読む =====
	bool SceneSerializer::Load(const std::string& path, World& world, Scene& scene) {
		world.Clear();
		scene.systemNames.clear();
		scene.systems.clear();

		std::ifstream file(path);
		if (!file.is_open()) {
			ReportProblem("[ECS] scene not found: " + path + "\n");
			return false;
		}
		// 第3引数 false: 壊れていても例外にせず discarded を返させる。
		// ordered_json なのは、部品の並び（＝Behaviour が呼ばれる順・インスペクタの並び）を書いた順のまま保つため
		const ordered_json root = ordered_json::parse(file, nullptr, false);
		if (root.is_discarded() || !root.is_object()) {
			ReportProblem("[ECS] scene is not valid JSON: " + path + "\n");
			return false;
		}
		FromJson(root, world, scene);
		return true;
	}

	// ===== JSON の中身で World と Scene を作り直す =====
	void SceneSerializer::FromJson(const ordered_json& root, World& world, Scene& scene) {
		world.Clear();
		scene.systemNames.clear();
		scene.systems.clear();
		if (!root.is_object()) { return; }

		// --- システム ---
		// value() はコピーを返す。**範囲 for に直接書かず、いったん変数に受けます**
		// （`x.value(...).items()` と書くと、items() を呼んだ時点で元の json が消え、消えた map を辿って落ちる）
		const ordered_json systems = root.value("systems", ordered_json::array());
		for (const ordered_json& name : systems) {
			if (!name.is_string()) { continue; }
			// 知らない名前も順番ごと覚えておく（保存で消さない）。回すのは知っているものだけ
			scene.systemNames.push_back(name.get<std::string>());
			const SystemRegistry::Info* info = SystemRegistry::FindByName(name.get<std::string>());
			if (!info) {
				ReportProblem("[ECS] unknown system: " + name.get<std::string>() + "\n");
				continue;
			}
			scene.systems.push_back(info->create());
		}

		// --- エンティティ（プレハブは出してから違う所を重ねる） ---
		const ordered_json entities = root.value("entities", ordered_json::array());
		for (const ordered_json& e : entities) {
			if (!e.is_object()) { continue; }
			const std::string name = e.value("name", std::string("Entity"));
			if (e.contains("prefab") && e["prefab"].is_string()) {
				// プレハブを出してから、ここに書いた「違う所」を重ねる
				Prefab::SpawnOptions options;
				options.rootName = name;
				options.overrides = &e;
				if (!Prefab::Instantiate(world, e["prefab"].get<std::string>(), options)) {
					// プレハブが無い: 書いてある違う所だけで作っておく（ファイルが戻れば次に読んだときつながる）
					Entity& entity = world.Create(name);
					entity.SetPrefabLink({ e["prefab"].get<std::string>(), name, entity.GetId() });
					LoadComponents(entity, e.value("components", ordered_json::object()));
				}
				continue;
			}
			Entity& entity = world.Create(name);
			LoadComponents(entity, e.value("components", ordered_json::object()));
		}
	}

	//=============================================================================
	// 保存
	//=============================================================================


	// ===== シーンのファイルに書く =====
	bool SceneSerializer::Save(const std::string& path, const World& world, const Scene& scene) {
		const ordered_json root = ToJson(world, scene);
		std::filesystem::create_directories(std::filesystem::path(path).parent_path());
		std::ofstream file(path);
		if (!file.is_open()) {
			ReportProblem("[ECS] cannot write scene: " + path + "\n");
			return false;
		}
		file << ToText(root);
		return true;
	}

	// ===== World と Scene を JSON にする =====
	ordered_json SceneSerializer::ToJson(const World& world, const Scene& scene) {
		// 並びを書いた順のまま残したいので ordered_json（json だとキーが辞書順に並び替わる）
		ordered_json root;
		root["systems"] = scene.systemNames;
		root["entities"] = ordered_json::array();
		for (const auto& entity : world.GetEntities()) {
			// プレハブから出たものは、親に「違う所だけ」を書く。子は親から作り直すので書かない
			if (entity->IsPrefabChild()) { continue; }
			if (entity->IsPrefabRoot()) {
				root["entities"].push_back(Prefab::SaveInstance(world, *entity));
				continue;
			}
			ordered_json e;
			e["name"] = entity->GetName();
			ordered_json components = ordered_json::object();
			for (ComponentTypeId type : entity->GetComponentTypes()) {
				const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
				if (!info) { continue; }
				// コンポーネント側は普通の json を返す。中身の並びは辞書順でかまわない
				json data = entity->GetRaw(type)->Save();
				RoundFloats(data);
				components[info->name] = ordered_json::parse(data.dump());
			}
			// 読めなかった部品は、読んだときの中身のまま後ろに付ける（丸めもしない。手を付けていないので）
			for (const auto& [typeName, data] : entity->GetUnregistered()) {
				if (!components.contains(typeName)) {
					components[typeName] = ordered_json::parse(data.dump());
				}
			}
			e["components"] = std::move(components);
			root["entities"].push_back(std::move(e));
		}
		return root;
	}
}
