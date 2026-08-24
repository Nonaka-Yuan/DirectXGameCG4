#include "AIBehaviorTable.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <algorithm>
#include <fstream>
#include <memory>
#include <unordered_map>

using json = nlohmann::json;

namespace {
	std::unordered_map<std::string, std::unique_ptr<AIBehaviorTable>>& TableCache() {
		static std::unordered_map<std::string, std::unique_ptr<AIBehaviorTable>> cache;
		return cache;
	}

	void Warn(const std::string& message) {
		OutputDebugStringA(("[AIBehaviorTable] " + message + "\n").c_str());
	}

	bool ParseAction(const std::string& text, AIAction& out) {
		if (text == "Wait") { out = AIAction::Wait; return true; }
		if (text == "Approach") { out = AIAction::Approach; return true; }
		if (text == "Retreat") { out = AIAction::Retreat; return true; }
		if (text == "Strafe") { out = AIAction::Strafe; return true; }
		if (text == "Step") { out = AIAction::Step; return true; }
		if (text == "BoostDash") { out = AIAction::BoostDash; return true; }
		if (text == "Melee") { out = AIAction::Melee; return true; }
		if (text == "Shot") { out = AIAction::Shot; return true; }
		return false;
	}

	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) {
			target = found->get<T>();
		}
	}
}

const AIBehaviorTable* AIBehaviorTable::Acquire(const std::string& name) {
	auto& cache = TableCache();
	auto found = cache.find(name);
	if (found != cache.end()) {
		return found->second.get();
	}

	auto table = std::make_unique<AIBehaviorTable>();
	table->Load("resources/ai/" + name + ".json");

	const AIBehaviorTable* result = table.get();
	cache.emplace(name, std::move(table));
	return result;
}

void AIBehaviorTable::Finalize() {
	TableCache().clear();
}

void AIBehaviorTable::Load(const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		Warn("open failed, using defaults: " + filePath);
		FillDefault();
		return;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& e) {
		Warn("parse failed (" + std::string(e.what()) + "): " + filePath);
		FillDefault();
		return;
	}

	auto zonesNode = root.find("zones");
	if (zonesNode == root.end() || !zonesNode->is_array()) {
		Warn("no \"zones\" array: " + filePath);
		FillDefault();
		return;
	}

	for (const json& zoneNode : *zonesNode) {
		AIZone zone;
		ReadTo(zoneNode, "name", zone.name);
		ReadTo(zoneNode, "maxDistance", zone.maxDistance);

		auto actionsNode = zoneNode.find("actions");
		if (actionsNode == zoneNode.end() || !actionsNode->is_array()) {
			Warn("zone \"" + zone.name + "\" has no actions");
			continue;
		}

		for (const json& entryNode : *actionsNode) {
			AIActionEntry entry;

			std::string actionText;
			ReadTo(entryNode, "action", actionText);
			if (!ParseAction(actionText, entry.action)) {
				Warn("unknown action \"" + actionText + "\" in zone \"" + zone.name + "\"");
				continue;
			}

			ReadTo(entryNode, "weight", entry.weight);
			ReadTo(entryNode, "durationFrames", entry.durationFrames);

			std::string tokenText;
			ReadTo(entryNode, "requireToken", tokenText);
			if (!tokenText.empty()) {
				entry.requiresToken = true;
				entry.tokenType = (tokenText == "melee")
					? AIDirector::AttackType::Melee
					: AIDirector::AttackType::Ranged;
			}

			if (entry.weight > 0) {
				zone.actions.push_back(entry);
			}
		}

		if (!zone.actions.empty()) {
			zones_.push_back(std::move(zone));
		}
	}

	if (zones_.empty()) {
		Warn("no usable zone: " + filePath);
		FillDefault();
		return;
	}

	// 近い順に並べておく。SelectZone は先頭から見て最初に収まった帯を返す
	std::sort(zones_.begin(), zones_.end(),
		[](const AIZone& a, const AIZone& b) { return a.maxDistance < b.maxDistance; });
}

void AIBehaviorTable::FillDefault() {
	AIZone close;
	close.name = "Close";
	close.maxDistance = 40.0f;
	close.actions = {
		{ AIAction::Retreat, 40, 40, false, AIDirector::AttackType::Ranged },
		{ AIAction::Step,    30, 20, false, AIDirector::AttackType::Ranged },
		{ AIAction::Shot,    30, 45, true,  AIDirector::AttackType::Ranged },
	};

	AIZone mid;
	mid.name = "Mid";
	mid.maxDistance = 120.0f;
	mid.actions = {
		{ AIAction::Shot,    40, 45, true,  AIDirector::AttackType::Ranged },
		{ AIAction::Strafe,  30, 50, false, AIDirector::AttackType::Ranged },
		{ AIAction::Step,    15, 20, false, AIDirector::AttackType::Ranged },
		{ AIAction::Approach,15, 40, false, AIDirector::AttackType::Ranged },
	};

	// far / near は Windows.h のマクロと衝突するので変数名に使えない
	AIZone farZone;
	farZone.name = "Far";
	farZone.maxDistance = 100000.0f;
	farZone.actions = {
		{ AIAction::Approach,  60, 50, false, AIDirector::AttackType::Ranged },
		{ AIAction::BoostDash, 30, 60, false, AIDirector::AttackType::Ranged },
		{ AIAction::Wait,      10, 30, false, AIDirector::AttackType::Ranged },
	};

	zones_ = { std::move(close), std::move(mid), std::move(farZone) };
}

const AIZone& AIBehaviorTable::SelectZone(float distance) const {
	for (const AIZone& zone : zones_) {
		if (distance <= zone.maxDistance) {
			return zone;
		}
	}
	return zones_.back();
}
