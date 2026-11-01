#include "GameState.h"

using nlohmann::json;

namespace EwanEngine::GameState {

	namespace {
		json& Table() {
			static json table = json::object();
			return table;
		}
	}

	json Get(const std::string& key) {
		const json& table = Table();
		auto it = table.find(key);
		return it != table.end() ? *it : json();
	}

	void Set(const std::string& key, json value) {
		if (value.is_null()) {
			Remove(key);
			return;
		}
		Table()[key] = std::move(value);
	}

	void Remove(const std::string& key) {
		Table().erase(key);
	}

	void Clear() {
		Table() = json::object();
	}

	json All() {
		return Table();
	}

	void Replace(const json& all) {
		Table() = all.is_object() ? all : json::object();
	}
}
