#include "Entity.h"
#include <algorithm>

namespace EwanEngine {

	void Entity::AddRaw(ComponentTypeId id, std::unique_ptr<IComponent> component) {
		if (!component || id == kInvalidComponentType) { return; }
		if (!components_.contains(id)) {
			order_.push_back(id);
		}
		components_[id] = std::move(component);
	}

	void Entity::RemoveRaw(ComponentTypeId id) {
		if (components_.erase(id) > 0) {
			std::erase(order_, id);
		}
	}

	IComponent* Entity::GetRaw(ComponentTypeId id) const {
		if (id == kInvalidComponentType) { return nullptr; }
		auto it = components_.find(id);
		return it == components_.end() ? nullptr : it->second.get();
	}
}
