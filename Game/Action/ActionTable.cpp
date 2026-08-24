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

	ReadTo(root, "defaultWeapon", defaultWeapon_);
	ReadTo(root, "muzzleJoint", muzzleJoint_);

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

		ReadTo(node, "derivedOnly", action.derivedOnly);
		ReadTo(node, "weapon", action.weapon);

		ReadTo(node, "startup", action.startup);
		ReadTo(node, "active", action.active);
		ReadTo(node, "recovery", action.recovery);
		ReadTo(node, "canMove", action.canMove);
		ReadTo(node, "upperBody", action.upperBody);
		ReadTo(node, "faceTarget", action.faceTarget);
		ReadTo(node, "cancelFrom", action.cancelFrom);
		ReadTo(node, "damage", action.damage);
		ReadTo(node, "downValue", action.downValue);
		ReadTo(node, "causesDown", action.causesDown);

		ReadTo(node, "next", action.next);
		ReadTo(node, "deriveFrom", action.deriveFrom);
		ReadTo(node, "deriveUntil", action.deriveUntil);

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

		// 技名でのキャンセル先。存在しない名前かどうかは、技表を読み終わってから確かめる
		auto cancelActionsNode = node.find("cancelActions");
		if (cancelActionsNode != node.end() && cancelActionsNode->is_array()) {
			for (const json& entry : *cancelActionsNode) {
				if (entry.is_string()) {
					action.cancelActions.push_back(entry.get<std::string>());
				} else {
					Warn("non-string cancelActions entry in " + action.name);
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
			ReadTo(*bulletNode, "burstCount", action.bullet.burstCount);
			ReadTo(*bulletNode, "burstInterval", action.bullet.burstInterval);

			// 連射は持続（active）の間だけ配られます。持続が足りないと黙って撃ち残すので、
			// 「3発と書いたのに2発しか出ない」で悩まないようここで気づけるようにする
			if (action.bullet.burstCount > 1) {
				int needed = (action.bullet.burstCount - 1) * action.bullet.burstInterval;
				if (action.active < needed) {
					Warn("\"" + action.name + "\": active " + std::to_string(action.active)
						+ " is too short for burstCount " + std::to_string(action.bullet.burstCount)
						+ " (needs " + std::to_string(needed) + "), later shots will not fire: " + filePath);
				}
			}

			// 見た目。書かなければ length が0のままなので従来の球で描かれる
			auto beamNode = bulletNode->find("beam");
			if (beamNode != bulletNode->end() && beamNode->is_object()) {
				ReadTo(*beamNode, "length", action.bullet.beam.length);
				ReadTo(*beamNode, "radius", action.bullet.beam.radius);
				ReadTo(*beamNode, "scrollSpeed", action.bullet.beam.scrollSpeed);
				ReadTo(*beamNode, "texture", action.bullet.beam.texture);
				ReadVector3To(*beamNode, "color", action.bullet.beam.color);

				// 縁のぼかし。書かなければ radiusScale が0のままで出ない
				auto haloNode = beamNode->find("halo");
				if (haloNode != beamNode->end() && haloNode->is_object()) {
					ReadTo(*haloNode, "radiusScale", action.bullet.beam.halo.radiusScale);
					ReadTo(*haloNode, "brightness", action.bullet.beam.halo.brightness);
					ReadTo(*haloNode, "texture", action.bullet.beam.halo.texture);
					ReadVector3To(*haloNode, "color", action.bullet.beam.halo.color);
				}
			}
		}

		// "melee" を書いた時点で近接技として扱う。弾は撃たなくなる
		auto meleeNode = node.find("melee");
		if (meleeNode != node.end() && meleeNode->is_object()) {
			action.melee.enabled = true;
			ReadTo(*meleeNode, "enabled", action.melee.enabled);
			ReadTo(*meleeNode, "radius", action.melee.radius);
			ReadVector3To(*meleeNode, "offset", action.melee.offset);
		}

		auto advanceNode = node.find("advance");
		if (advanceNode != node.end() && advanceNode->is_object()) {
			ReadTo(*advanceNode, "speed", action.advance.speed);
			ReadTo(*advanceNode, "frames", action.advance.frames);
			ReadTo(*advanceNode, "maxRange", action.advance.maxRange);
			ReadTo(*advanceNode, "stopDistance", action.advance.stopDistance);
			ReadTo(*advanceNode, "clip", action.advance.clip);
		}

		actions_.push_back(std::move(action));
	}

	if (actions_.empty()) {
		Warn("\"actions\" was empty: " + filePath);
		FillDefault();
		return;
	}

	// 技名の綴り間違いは、実行してみても「派生しない」としか見えず原因を追いにくい。
	// 全部読み終わった今なら前方参照も解けるので、ここでまとめて指摘しておく
	for (const ActionData& action : actions_) {
		if (!action.next.empty() && IndexOfName(action.next) < 0) {
			Warn("\"next\" points to an unknown action: " + action.name + " -> " + action.next);
		}
		for (const std::string& name : action.cancelActions) {
			if (IndexOfName(name) < 0) {
				Warn("\"cancelActions\" points to an unknown action: " + action.name + " -> " + name);
			}
		}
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
		// 格闘の2段目以降は同じ input を持つが、ボタンからは出せない
		if (actions_[i].input == input && !actions_[i].derivedOnly) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

int ActionTable::IndexOfName(const std::string& name) const {
	for (size_t i = 0; i < actions_.size(); ++i) {
		if (actions_[i].name == name) {
			return static_cast<int>(i);
		}
	}
	return -1;
}
