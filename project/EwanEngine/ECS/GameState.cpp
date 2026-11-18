#include "GameState.h"

using nlohmann::json;

namespace EwanEngine::GameState {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== 値の表 =====
		json& Table() {
			// 関数の中の static: 初めて呼んだときに作る（ほかの static の初期化の順に左右されない）
			static json table = json::object();
			return table;
		}
	}

	//=============================================================================
	// 1つずつ読み書き
	//=============================================================================


	// ===== 値を読む =====
	json Get(const std::string& key) {
		const json& table = Table();
		auto it = table.find(key);
		return it != table.end() ? *it : json();
	}

	// ===== 値を書く =====
	void Set(const std::string& key, json value) {
		if (value.is_null()) {
			Remove(key);
			return;
		}
		Table()[key] = std::move(value);
	}

	// ===== 値を消す =====
	void Remove(const std::string& key) {
		Table().erase(key);
	}

	//=============================================================================
	// 全部
	//=============================================================================


	// ===== 全部消す =====
	void Clear() {
		Table() = json::object();
	}

	// ===== 全部の写し =====
	json All() {
		return Table();
	}

	// ===== 全部を差し替える =====
	void Replace(const json& all) {
		Table() = all.is_object() ? all : json::object();
	}
}
