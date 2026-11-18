#include "Entity.h"

#include <algorithm>

namespace EwanEngine {

	//=============================================================================
	// 部品の付け外し（番号で）
	//=============================================================================


	// ===== 部品を付ける =====
	void Entity::AddRaw(ComponentTypeId id, std::unique_ptr<IComponent> component) {
		if (!component || id == kInvalidComponentType) { return; }
		if (!components_.contains(id)) {
			order_.push_back(id);
		}
		components_[id] = std::move(component);
	}

	// ===== 部品を外す =====
	void Entity::RemoveRaw(ComponentTypeId id) {
		if (components_.erase(id) > 0) {
			std::erase(order_, id); // std::erase: 同じ値の要素を取り除く（付けた順の一覧からも外す）
		}
	}

	// ===== 部品を取る =====
	IComponent* Entity::GetRaw(ComponentTypeId id) const {
		if (id == kInvalidComponentType) { return nullptr; }
		auto it = components_.find(id);
		return it == components_.end() ? nullptr : it->second.get();
	}
}
