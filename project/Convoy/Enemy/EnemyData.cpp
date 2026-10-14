#include "EnemyData.h"
#include "externals/nlohmann/json.hpp"
#include <algorithm>
#include <fstream>
#include <set>

using namespace MyMath;

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[EnemyTable] " + message + "\n").c_str());
	}

	/// <summary>"walker" と "flyer" の既定値。ファイルが無い・その種類が無いときに使う</summary>
	EnemyData DefaultWalker() {
		return EnemyData{};
	}

	EnemyData DefaultFlyer() {
		EnemyData data;
		data.behavior = EnemyBehavior::kFlyer;
		data.hp = 2;
		data.halfSize = { 1.0f, 0.6f };
		data.color = { 0.55f, 0.25f, 0.75f, 1.0f };
		return data;
	}

	bool ParseBehavior(const std::string& name, EnemyBehavior& out) {
		if (name == "walker") {
			out = EnemyBehavior::kWalker;
			return true;
		}
		if (name == "flyer") {
			out = EnemyBehavior::kFlyer;
			return true;
		}
		return false;
	}

	template <typename T>
	void Read(const nlohmann::json& json, const char* key, T& value) {
		if (json.contains(key)) {
			value = json[key].get<T>();
		}
	}

	/// <summary>1種類分を読む。behavior を先に読んで、その動き方の既定値から上書きする</summary>
	EnemyData ParseEnemy(const std::string& type, const nlohmann::json& json) {
		EnemyBehavior behavior = EnemyBehavior::kWalker;
		if (json.contains("behavior")) {
			const std::string name = json["behavior"].get<std::string>();
			if (!ParseBehavior(name, behavior)) {
				Warn("'" + type + "': unknown behavior '" + name + "' (walker / flyer). using walker");
			}
		}
		EnemyData data = (behavior == EnemyBehavior::kFlyer) ? DefaultFlyer() : DefaultWalker();
		data.behavior = behavior;

		Read(json, "hp", data.hp);
		Read(json, "halfWidth", data.halfSize.x);
		Read(json, "halfHeight", data.halfSize.y);
		if (json.contains("color") && json["color"].is_array() && json["color"].size() >= 3) {
			const auto& c = json["color"];
			data.color = { c[0].get<float>(), c[1].get<float>(), c[2].get<float>(), c.size() >= 4 ? c[3].get<float>() : 1.0f };
		}
		Read(json, "contactDamage", data.contactDamage);

		Read(json, "walkSpeed", data.walkSpeed);
		Read(json, "turnAtEdge", data.turnAtEdge);
		Read(json, "gravity", data.gravity);
		Read(json, "maxFallSpeed", data.maxFallSpeed);

		Read(json, "flySpeed", data.flySpeed);
		Read(json, "hoverHeight", data.hoverHeight);
		Read(json, "hoverOffsetX", data.hoverOffsetX);
		Read(json, "followRate", data.followRate);
		Read(json, "windupFrames", data.windupFrames);
		Read(json, "shotCount", data.shotCount);
		Read(json, "shotInterval", data.shotInterval);
		Read(json, "leaveDelay", data.leaveDelay);
		Read(json, "leaveSpeed", data.leaveSpeed);
		Read(json, "bulletSpeed", data.bulletSpeed);
		Read(json, "bulletDamage", data.bulletDamage);

		// 打ち間違えたキーは黙って無視されるので、知らないキーを知らせる（"_" で始まるキーはメモ書き用）
		static const std::set<std::string> kKnownKeys = {
			"behavior", "hp", "halfWidth", "halfHeight", "color", "contactDamage",
			"walkSpeed", "turnAtEdge", "gravity", "maxFallSpeed",
			"flySpeed", "hoverHeight", "hoverOffsetX", "followRate", "windupFrames",
			"shotCount", "shotInterval", "leaveDelay", "leaveSpeed", "bulletSpeed", "bulletDamage",
		};
		for (auto it = json.begin(); it != json.end(); ++it) {
			if (!it.key().starts_with("_") && !kKnownKeys.contains(it.key())) {
				Warn("'" + type + "': unknown key '" + it.key() + "' (typo?)");
			}
		}
		return data;
	}
}

void EnemyTable::Load(const std::string& path) {
	table_.clear();
	table_["walker"] = DefaultWalker();
	table_["flyer"] = DefaultFlyer();

	std::ifstream file(path);
	if (!file.is_open()) {
		Warn("missing file " + path + ". using built-in walker / flyer");
		return;
	}
	try {
		nlohmann::json json;
		file >> json;
		for (auto it = json.begin(); it != json.end(); ++it) {
			if (it.key().starts_with("_") || !it.value().is_object()) {
				continue;
			}
			table_[it.key()] = ParseEnemy(it.key(), it.value());
		}
	} catch (const nlohmann::json::exception& e) {
		Warn("broken file " + path + ": " + e.what());
	}
}

const EnemyData* EnemyTable::Find(const std::string& type) const {
	const auto it = table_.find(type);
	return (it != table_.end()) ? &it->second : nullptr;
}

std::vector<std::string> EnemyTable::GetTypeNames() const {
	std::vector<std::string> names;
	for (const auto& [name, data] : table_) {
		names.push_back(name);
	}
	std::sort(names.begin(), names.end());
	return names;
}
