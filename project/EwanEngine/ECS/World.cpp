#include "World.h"

#include <algorithm>
#include <cassert>

namespace EwanEngine {

	//=============================================================================
	// 作る
	//=============================================================================


	// ===== 次の番号で作る =====
	Entity& World::Create(std::string name) {
		auto entity = std::make_unique<Entity>(nextId_++, std::move(name));
		Entity& ref = *entity;
		byId_[ref.GetId()] = &ref;
		byName_[ref.GetName()].push_back(&ref); // 最後に足すので、名前の並びも World の順のまま
		entities_.push_back(std::move(entity));
		return ref;
	}

	// ===== 番号を決めて作る =====
	Entity& World::CreateWithId(EntityId id, std::string name) {
		assert(id != kInvalidEntity && !byId_.contains(id) && "World::CreateWithId: その番号はもう使われています");
		auto entity = std::make_unique<Entity>(id, std::move(name));
		Entity& ref = *entity;
		byId_[ref.GetId()] = &ref;
		byName_[ref.GetName()].push_back(&ref); // 最後に足すので、名前の並びも World の順のまま
		entities_.push_back(std::move(entity));
		// 次に作る物が同じ番号にならないように
		nextId_ = (std::max)(nextId_, id + 1);
		return ref;
	}

	//=============================================================================
	// 消す
	//=============================================================================


	// ===== 消す予約 =====
	void World::Destroy(EntityId id) {
		if (byId_.contains(id)) {
			pendingDestroy_.push_back(id);
		}
	}

	// ===== 予約した物を実際に消す =====
	void World::FlushDestroyed() {
		if (pendingDestroy_.empty()) { return; }
		for (EntityId id : pendingDestroy_) {
			auto it = byId_.find(id);
			if (it == byId_.end()) { continue; }
			UnindexName(*it->second);
			byId_.erase(it);
		}
		// std::erase_if: 番号の表から外れた物を、並びを保ったまま取り除く
		std::erase_if(entities_, [this](const std::unique_ptr<Entity>& entity) {
			return !byId_.contains(entity->GetId());
		});
		pendingDestroy_.clear();
	}

	// ===== 全部すぐ消す =====
	void World::Clear() {
		entities_.clear();
		byId_.clear();
		byName_.clear();
		pendingDestroy_.clear();
		postKicks_.Clear();
	}

	//=============================================================================
	// 探す
	//=============================================================================


	// ===== 番号で探す =====
	Entity* World::Find(EntityId id) const {
		auto it = byId_.find(id);
		return it == byId_.end() ? nullptr : it->second;
	}

	// ===== 名前で探す =====
	Entity* World::FindByName(const std::string& name) const {
		auto it = byName_.find(name);
		return it == byName_.end() || it->second.empty() ? nullptr : it->second.front();
	}

	//=============================================================================
	// 名前を変える・名前の索引
	//=============================================================================


	// ===== 名前を変える =====
	void World::Rename(Entity& entity, std::string name) {
		if (entity.GetName() == name) { return; }
		const std::string old = entity.GetName();
		entity.SetName(std::move(name));
		// 変えた物が並びのどこに入るかは分からないので、両方の名前を World の順で集め直す（名前を変えるのはエディタの操作だけ）
		RebuildNameIndex(old);
		RebuildNameIndex(entity.GetName());
	}

	// ===== 索引から外す =====
	void World::UnindexName(const Entity& entity) {
		auto it = byName_.find(entity.GetName());
		if (it == byName_.end()) { return; }
		std::erase_if(it->second, [&entity](Entity* e) { return e == &entity; });
		if (it->second.empty()) { byName_.erase(it); }
	}

	// ===== 1つの名前の並びを作り直す =====
	void World::RebuildNameIndex(const std::string& name) {
		std::vector<Entity*> found;
		for (const auto& entity : entities_) {
			if (entity->GetName() == name) { found.push_back(entity.get()); }
		}
		if (found.empty()) {
			byName_.erase(name);
		} else {
			byName_[name] = std::move(found);
		}
	}
}
