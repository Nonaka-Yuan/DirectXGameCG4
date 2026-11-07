#include "Registry.h"
#include <algorithm>
#include <cassert>
#include <unordered_map>

namespace EwanEngine {

	namespace {
		// 関数の中の static にして、作られる順番の問題（static 初期化順序の不定）を避ける
		std::vector<ComponentRegistry::Info>& Components() {
			static std::vector<ComponentRegistry::Info> list;
			return list;
		}

		/// <summary>名前 → 番号。**外しても消さない**ので、同じ名前はいつも同じ番号になる</summary>
		std::unordered_map<std::string, ComponentTypeId>& ComponentIds() {
			static std::unordered_map<std::string, ComponentTypeId> ids;
			return ids;
		}

		std::vector<SystemRegistry::Info>& Systems() {
			static std::vector<SystemRegistry::Info> list;
			return list;
		}
	}

	void ComponentRegistry::Add(const std::string& name, std::optional<std::type_index> type, std::function<std::unique_ptr<IComponent>()> create, std::vector<std::string> requiredSystems) {
		auto& ids = ComponentIds();
		auto [idIt, inserted] = ids.try_emplace(name, static_cast<ComponentTypeId>(ids.size() + 1));
		Info info{ name, idIt->second, type, std::move(create), std::move(requiredSystems) };

		auto& list = Components();
		// 同じ名前の二重登録はゲームの再起動（Restart Game）で起きうる。後から来た方で置き換える
		auto it = std::find_if(list.begin(), list.end(), [&](const Info& i) { return i.name == name; });
		if (it != list.end()) {
			assert(it->type == info.type && "同じ名前に別の型を登録しようとしています");
			*it = std::move(info);
			return;
		}
		list.push_back(std::move(info));
	}

	void ComponentRegistry::Unregister(const std::string& name) {
		std::erase_if(Components(), [&](const Info& i) { return i.name == name; });
	}

	const ComponentRegistry::Info* ComponentRegistry::FindByName(const std::string& name) {
		for (const Info& info : Components()) {
			if (info.name == name) { return &info; }
		}
		return nullptr;
	}

	const ComponentRegistry::Info* ComponentRegistry::FindById(ComponentTypeId id) {
		for (const Info& info : Components()) {
			if (info.id == id) { return &info; }
		}
		return nullptr;
	}

	ComponentTypeId ComponentRegistry::FindIdByType(std::type_index type) {
		for (const Info& info : Components()) {
			if (info.type == type) { return info.id; }
		}
		return kInvalidComponentType;
	}

	const std::vector<ComponentRegistry::Info>& ComponentRegistry::GetAll() {
		return Components();
	}

	void SystemRegistry::Add(Info info) {
		auto& list = Systems();
		auto it = std::find_if(list.begin(), list.end(), [&](const Info& i) { return i.name == info.name; });
		if (it != list.end()) {
			*it = std::move(info);
			return;
		}
		list.push_back(std::move(info));
	}

	void SystemRegistry::Unregister(const std::string& name) {
		std::erase_if(Systems(), [&](const Info& i) { return i.name == name; });
	}

	const SystemRegistry::Info* SystemRegistry::FindByName(const std::string& name) {
		for (const Info& info : Systems()) {
			if (info.name == name) { return &info; }
		}
		return nullptr;
	}
}
