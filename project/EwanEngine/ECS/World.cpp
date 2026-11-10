#include "World.h"
#include <algorithm>
#include <cassert>

namespace EwanEngine {

	Entity& World::Create(std::string name) {
		auto entity = std::make_unique<Entity>(nextId_++, std::move(name));
		Entity& ref = *entity;
		byId_[ref.GetId()] = &ref;
		entities_.push_back(std::move(entity));
		return ref;
	}

	Entity& World::CreateWithId(EntityId id, std::string name) {
		assert(id != kInvalidEntity && !byId_.contains(id) && "World::CreateWithId: その番号はもう使われています");
		auto entity = std::make_unique<Entity>(id, std::move(name));
		Entity& ref = *entity;
		byId_[ref.GetId()] = &ref;
		entities_.push_back(std::move(entity));
		// 次に作る物が同じ番号にならないように
		nextId_ = (std::max)(nextId_, id + 1);
		return ref;
	}

	void World::Destroy(EntityId id) {
		if (byId_.contains(id)) {
			pendingDestroy_.push_back(id);
		}
	}

	void World::FlushDestroyed() {
		if (pendingDestroy_.empty()) { return; }
		for (EntityId id : pendingDestroy_) {
			byId_.erase(id);
		}
		std::erase_if(entities_, [this](const std::unique_ptr<Entity>& entity) {
			return !byId_.contains(entity->GetId());
		});
		pendingDestroy_.clear();
	}

	void World::Clear() {
		entities_.clear();
		byId_.clear();
		pendingDestroy_.clear();
		postKicks_.Clear();
	}

	Entity* World::Find(EntityId id) const {
		auto it = byId_.find(id);
		return it == byId_.end() ? nullptr : it->second;
	}

	Entity* World::FindByName(const std::string& name) const {
		for (const auto& entity : entities_) {
			if (entity->GetName() == name) { return entity.get(); }
		}
		return nullptr;
	}
}
