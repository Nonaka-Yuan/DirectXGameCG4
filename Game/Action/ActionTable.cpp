#include "ActionTable.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <fstream>
#include <unordered_map>

using namespace MyMath;
using json = nlohmann::json;

bool ActionData::CanCancelInto(CancelTarget target) const {
	for (CancelTarget allowed : cancelInto) {
		if (allowed == target) {
			return true;
		}
	}
	return false;
}

namespace {
	/// <summary>機体名 → 技表。unique_ptr なのは Acquire が返す参照を安定させるため</summary>
	std::unordered_map<std::string, std::unique_ptr<ActionTable>>& TableCache() {
		static std::unordered_map<std::string, std::unique_ptr<ActionTable>> cache;
		return cache;
	}

	void Warn(const std::string& message) {
		OutputDebugStringA(("[ActionTable] " + message + "\n").c_str());
	}

	ActionInput ParseInput(const std::string& text) {
		if (text == "sub") { return ActionInput::Sub; }
		if (text == "melee") { return ActionInput::Melee; }
		if (text == "special") { return ActionInput::Special; }
		return ActionInput::Shot;
	}

	ReloadType ParseReloadType(const std::string& text) {
		return (text == "magazine") ? ReloadType::Magazine : ReloadType::Constant;
	}

	bool ParseCancelTarget(const std::string& text, CancelTarget& out) {
		if (text == "Step") { out = CancelTarget::Step; return true; }
		if (text == "BoostDash") { out = CancelTarget::BoostDash; return true; }
		return false;
	}

	/// <summary>キーが無ければ既定値を残す、を全型で同じ書き方にするための小物</summary>
	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) {
			target = found->get<T>();
		}
	}

	void ReadVector3To(const json& node, const char* key, Vector3& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 3) {
			return;
		}
		target = { (*found)[0].get<float>(), (*found)[1].get<float>(), (*found)[2].get<float>() };
	}
}

const ActionTable* ActionTable::Acquire(const std::string& modelName) {
	auto& cache = TableCache();
	auto found = cache.find(modelName);
	if (found != cache.end()) {
		return found->second.get();
	}

	auto table = std::make_unique<ActionTable>();
	table->Load("resources/actions/" + modelName + ".json");

	const ActionTable* result = table.get();
	cache.emplace(modelName, std::move(table));
	return result;
}

void ActionTable::Finalize() {
	TableCache().clear();
}

void ActionTable::Load(const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		// 機体を追加した直後などJSONがまだ無い状態でも起動できるようにしておく。
		// 黙って何も出ないと原因が分からないので、必ず警告を残す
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

	auto actionsNode = root.find("actions");
	if (actionsNode == root.end() || !actionsNode->is_array()) {
		Warn("no \"actions\" array: " + filePath);
		FillDefault();
		return;
	}

	for (const json& node : *actionsNode) {
		ActionData action;

		ReadTo(node, "name", action.name);

		std::string inputText = "shot";
		ReadTo(node, "input", inputText);
		action.input = ParseInput(inputText);

		ReadTo(node, "startup", action.startup);
		ReadTo(node, "active", action.active);
		ReadTo(node, "recovery", action.recovery);
		ReadTo(node, "canMove", action.canMove);
		ReadTo(node, "cancelFrom", action.cancelFrom);
		ReadTo(node, "damage", action.damage);
		ReadTo(node, "downValue", action.downValue);
		ReadTo(node, "causesDown", action.causesDown);

		auto ammoNode = node.find("ammo");
		if (ammoNode != node.end() && ammoNode->is_object()) {
			ReadTo(*ammoNode, "max", action.ammoMax);
			ReadTo(*ammoNode, "reloadFrames", action.reloadFrames);

			std::string typeText = "constant";
			ReadTo(*ammoNode, "type", typeText);
			action.reloadType = ParseReloadType(typeText);
		}

		auto cancelNode = node.find("cancelInto");
		if (cancelNode != node.end() && cancelNode->is_array()) {
			for (const json& entry : *cancelNode) {
				CancelTarget target{};
				if (entry.is_string() && ParseCancelTarget(entry.get<std::string>(), target)) {
					action.cancelInto.push_back(target);
				} else {
					Warn("unknown cancelInto entry in " + action.name);
				}
			}
		}

		auto bulletNode = node.find("bullet");
		if (bulletNode != node.end() && bulletNode->is_object()) {
			ReadTo(*bulletNode, "speed", action.bullet.speed);
			ReadTo(*bulletNode, "lifeFrames", action.bullet.lifeFrames);
			ReadTo(*bulletNode, "radius", action.bullet.radius);
			ReadTo(*bulletNode, "homing", action.bullet.homing);
			ReadVector3To(*bulletNode, "muzzleOffset", action.bullet.muzzleOffset);
		}

		actions_.push_back(std::move(action));
	}

	if (actions_.empty()) {
		Warn("\"actions\" was empty: " + filePath);
		FillDefault();
	}
}

void ActionTable::FillDefault() {
	ActionData action;
	action.name = "MainShot";
	action.input = ActionInput::Shot;
	action.cancelInto = { CancelTarget::Step, CancelTarget::BoostDash };
	actions_.push_back(std::move(action));
}

const ActionData* ActionTable::Find(ActionInput input) const {
	int index = IndexOf(input);
	return (index >= 0) ? &actions_[static_cast<size_t>(index)] : nullptr;
}

int ActionTable::IndexOf(ActionInput input) const {
	for (size_t i = 0; i < actions_.size(); ++i) {
		if (actions_[i].input == input) {
			return static_cast<int>(i);
		}
	}
	return -1;
}
