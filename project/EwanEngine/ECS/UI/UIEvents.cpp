#include "UIEvents.h"

#include <unordered_map>
#include <unordered_set>

#include "ECS/Hierarchy.h"
#include "ECS/World.h"

namespace EwanEngine::UIEvents {

	namespace {

		//=============================================================================
		// 控え
		//=============================================================================


		/// <summary>World ごと・エンティティごとの控え（シーンを切り替えると World が別になるので World で分ける）</summary>
		std::unordered_map<const World*, std::unordered_map<EntityId, std::vector<Action>>> g_actions;
	}

	//=============================================================================
	// 押したことを控える・読む・消す
	//=============================================================================


	// ===== 押したことを親へ順に控える =====
	int Click(World& world, Entity& button, const std::string& action) {
		auto& byEntity = g_actions[&world];
		int delivered = 0;
		// 押した物 → 親 → 祖先（輪になっていても止まるよう、見た物を覚える）
		std::unordered_set<const Entity*> seen;
		Entity* current = &button;
		// insert の second は「新しく入ったか」（もう見た物なら false で止まる）
		while (current && seen.insert(current).second) {
			byEntity[current->GetId()].push_back({ action, button.GetId() });
			++delivered;
			const std::string& parent = Hierarchy::ParentName(*current);
			current = parent.empty() ? nullptr : world.FindByName(parent);
		}
		return delivered;
	}

	// ===== 届いている控えを読む =====
	const std::vector<Action>* Get(const World& world, EntityId entity) {
		auto w = g_actions.find(&world);
		if (w == g_actions.end()) { return nullptr; }
		auto e = w->second.find(entity);
		return e == w->second.end() || e->second.empty() ? nullptr : &e->second;
	}

	// ===== 控えを全部消す =====
	void Clear(const World& world) { g_actions.erase(&world); }
}
