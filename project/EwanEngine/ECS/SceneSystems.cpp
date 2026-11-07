#include "SceneSystems.h"
#include "Registry.h"
#include <algorithm>
#include <iterator>

namespace EwanEngine::SceneSystems {

	namespace {
		/// <summary>
		/// 標準の順番。入力 → 動かす → 行列 → 判定 → カメラ → 描く。新しいシステムを足したら、ここにも足す
		/// </summary>
		constexpr const char* kStandardOrder[] = {
			"PlayerInput", "InputCommand", "CommandMove", "Behaviours", "CharacterBody",
			"Transform", "Collision", "Camera", "Render", "Effects", "Audio", "UI", "ColliderGizmo",
		};
		constexpr int kNotInOrder = -1;

		int RankOf(const std::string& system) {
			const auto* it = std::find_if(std::begin(kStandardOrder), std::end(kStandardOrder), [&](const char* name) { return system == name; });
			return it == std::end(kStandardOrder) ? kNotInOrder : static_cast<int>(it - std::begin(kStandardOrder));
		}

		/// <summary>systemNames の `position` より前で、実際に回している数（systems の中の位置）。登録されていない名前は systems に無い</summary>
		std::ptrdiff_t RunningIndex(const SceneSerializer::Scene& scene, size_t position) {
			return std::count_if(scene.systemNames.begin(), scene.systemNames.begin() + position,
				[](const std::string& name) { return SystemRegistry::FindByName(name) != nullptr; });
		}
	}

	std::vector<Need> FindNeeded(const World& world) {
		std::vector<Need> needs;
		for (const auto& entity : world.GetEntities()) {
			for (ComponentTypeId type : entity->GetComponentTypes()) {
				const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
				if (!info) { continue; }
				for (const std::string& system : info->requiredSystems) {
					const bool known = std::any_of(needs.begin(), needs.end(), [&](const Need& need) { return need.system == system; });
					if (!known && SystemRegistry::FindByName(system)) { needs.push_back({ system, entity->GetName(), info->name }); }
				}
			}
		}
		return needs;
	}

	bool Has(const SceneSerializer::Scene& scene, const std::string& system) {
		return std::find(scene.systemNames.begin(), scene.systemNames.end(), system) != scene.systemNames.end();
	}

	void Insert(SceneSerializer::Scene& scene, const std::string& system) {
		const SystemRegistry::Info* info = SystemRegistry::FindByName(system);
		if (!info || Has(scene, system)) { return; }

		const int rank = RankOf(system);
		size_t position = scene.systemNames.size();
		if (rank != kNotInOrder) {
			for (size_t i = 0; i < scene.systemNames.size(); ++i) {
				if (RankOf(scene.systemNames[i]) > rank) {
					position = i;
					break;
				}
			}
		}
		scene.systems.insert(scene.systems.begin() + RunningIndex(scene, position), info->create());
		scene.systemNames.insert(scene.systemNames.begin() + position, system);
	}

	void Remove(SceneSerializer::Scene& scene, const std::string& system) {
		const auto it = std::find(scene.systemNames.begin(), scene.systemNames.end(), system);
		if (it == scene.systemNames.end()) { return; }
		if (SystemRegistry::FindByName(system)) {
			scene.systems.erase(scene.systems.begin() + RunningIndex(scene, static_cast<size_t>(it - scene.systemNames.begin())));
		}
		scene.systemNames.erase(it);
	}
}
