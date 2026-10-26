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

	/// <summary>"walker"・"flyer"・"boss" の既定値。ファイルが無い・その種類が無いときに使う</summary>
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

	/// <summary>プレイヤーの人型（半分 0.8 × 1.5）の2倍の大きさ</summary>
	EnemyData DefaultBoss() {
		EnemyData data;
		data.behavior = EnemyBehavior::kBoss;
		data.hp = 20;
		data.halfSize = { 1.6f, 3.0f };
		// モデルを使うときは色はモデルに掛ける色になるので白（予兆のときだけ色を付ける）
		data.color = { 1.0f, 1.0f, 1.0f, 1.0f };
		data.walkSpeed = 0.05f;
		data.shotCount = 1;
		data.bulletSpeed = 0.3f;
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
		if (name == "boss") {
			out = EnemyBehavior::kBoss;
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
				Warn("'" + type + "': unknown behavior '" + name + "' (walker / flyer / boss). using walker");
			}
		}
		EnemyData data;
		switch (behavior) {
		case EnemyBehavior::kWalker: data = DefaultWalker(); break;
		case EnemyBehavior::kFlyer: data = DefaultFlyer(); break;
		case EnemyBehavior::kBoss: data = DefaultBoss(); break;
		}
		data.behavior = behavior;

		Read(json, "hp", data.hp);
		Read(json, "halfWidth", data.halfSize.x);
		Read(json, "halfHeight", data.halfSize.y);
		if (json.contains("color") && json["color"].is_array() && json["color"].size() >= 3) {
			const auto& c = json["color"];
			data.color = { c[0].get<float>(), c[1].get<float>(), c[2].get<float>(), c.size() >= 4 ? c[3].get<float>() : 1.0f };
		}
		Read(json, "contactDamage", data.contactDamage);
		Read(json, "exp", data.exp);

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

		Read(json, "introFrames", data.introFrames);
		Read(json, "walkFrames", data.walkFrames);
		Read(json, "jumpSpeed", data.jumpSpeed);
		Read(json, "jumpTriggerHeight", data.jumpTriggerHeight);
		Read(json, "jumpTriggerRange", data.jumpTriggerRange);
		Read(json, "meleeRange", data.meleeRange);
		Read(json, "meleeReach", data.meleeReach);
		Read(json, "meleeBottom", data.meleeBottom);
		Read(json, "meleeTop", data.meleeTop);
		Read(json, "meleeWindupFrames", data.meleeWindupFrames);
		Read(json, "meleeActiveFrames", data.meleeActiveFrames);
		Read(json, "meleeRecoverFrames", data.meleeRecoverFrames);
		Read(json, "meleeDamage", data.meleeDamage);
		Read(json, "meleeLungeSpeed", data.meleeLungeSpeed);
		Read(json, "shotWindupFrames", data.shotWindupFrames);
		Read(json, "shotRecoverFrames", data.shotRecoverFrames);
		Read(json, "angryShotCount", data.angryShotCount);
		Read(json, "angrySpreadDegrees", data.angrySpreadDegrees);
		Read(json, "angryTimeScale", data.angryTimeScale);

		Read(json, "slamEvery", data.slamEvery);
		Read(json, "slamWhenPlayerVehicle", data.slamWhenPlayerVehicle);
		Read(json, "slamWindupFrames", data.slamWindupFrames);
		Read(json, "slamRiseSpeed", data.slamRiseSpeed);
		Read(json, "slamHeight", data.slamHeight);
		Read(json, "slamTrackFrames", data.slamTrackFrames);
		Read(json, "slamTrackSpeed", data.slamTrackSpeed);
		Read(json, "slamHangFrames", data.slamHangFrames);
		Read(json, "slamFallSpeed", data.slamFallSpeed);
		Read(json, "slamRecoverFrames", data.slamRecoverFrames);
		Read(json, "shockwaveSpeed", data.shockwaveSpeed);
		Read(json, "shockwaveHalfWidth", data.shockwaveHalfWidth);
		Read(json, "shockwaveHalfHeight", data.shockwaveHalfHeight);
		Read(json, "shockwaveLifeFrames", data.shockwaveLifeFrames);
		Read(json, "shockwaveDamage", data.shockwaveDamage);

		Read(json, "meleeClipStartup", data.meleeClipStartup);
		Read(json, "meleeClipActive", data.meleeClipActive);
		Read(json, "meleeClipTotal", data.meleeClipTotal);
		Read(json, "shotClipFire", data.shotClipFire);
		Read(json, "shotClipTotal", data.shotClipTotal);
		Read(json, "slamClipHold", data.slamClipHold);
		Read(json, "slamClipTotal", data.slamClipTotal);
		Read(json, "runAnimSpeed", data.runAnimSpeed);

		if (json.contains("model") && json["model"].is_object()) {
			const nlohmann::json& model = json["model"];
			Read(model, "name", data.model.name);
			Read(model, "scale", data.model.scale);
			Read(model, "yawRightDegrees", data.model.yawRightDegrees);
			Read(model, "footOffset", data.model.footOffset);
			Read(model, "muzzleJoint", data.model.muzzleJoint);
			Read(model, "muzzleForward", data.model.muzzleForward);
			Read(model, "meleeWeapon", data.model.meleeWeapon);
			Read(model, "shotWeapon", data.model.shotWeapon);
			Read(model, "defaultWeapon", data.model.defaultWeapon);
			Read(model, "aim", data.model.aim);
			Read(model, "aimDegrees", data.model.aimDegrees);
			Read(model, "aimPivot", data.model.aimPivot);
			Read(model, "aimTurnDegrees", data.model.aimTurnDegrees);
			Read(model, "idleSpeed", data.model.idleSpeed);
			if (!data.model.aim.empty() && data.model.aim != "player" && data.model.aim != "fixed") {
				Warn("'" + type + "': model.aim must be \"player\" or \"fixed\" (got '" + data.model.aim + "')");
			}
			if (model.contains("clips") && model["clips"].is_object()) {
				for (auto it = model["clips"].begin(); it != model["clips"].end(); ++it) {
					data.model.clips[it.key()] = it.value().get<std::string>();
				}
			}
			static const std::set<std::string> kKnownModelKeys = {
				"name", "scale", "yawRightDegrees", "footOffset", "clips", "muzzleJoint", "muzzleForward",
				"meleeWeapon", "shotWeapon", "defaultWeapon", "aim", "aimDegrees", "aimPivot", "aimTurnDegrees", "idleSpeed",
			};
			for (auto it = model.begin(); it != model.end(); ++it) {
				if (!it.key().starts_with("_") && !kKnownModelKeys.contains(it.key())) {
					Warn("'" + type + "': unknown key 'model." + it.key() + "' (typo?)");
				}
			}
		}

		// 打ち間違えたキーは黙って無視されるので、知らないキーを知らせる（"_" で始まるキーはメモ書き用）
		static const std::set<std::string> kKnownKeys = {
			"behavior", "hp", "halfWidth", "halfHeight", "color", "contactDamage", "exp",
			"walkSpeed", "turnAtEdge", "gravity", "maxFallSpeed",
			"flySpeed", "hoverHeight", "hoverOffsetX", "followRate", "windupFrames",
			"shotCount", "shotInterval", "leaveDelay", "leaveSpeed", "bulletSpeed", "bulletDamage",
			"introFrames", "walkFrames", "jumpSpeed", "jumpTriggerHeight", "jumpTriggerRange",
			"meleeRange", "meleeReach", "meleeBottom", "meleeTop", "meleeWindupFrames", "meleeActiveFrames",
			"meleeRecoverFrames", "meleeDamage", "meleeLungeSpeed", "shotWindupFrames", "shotRecoverFrames",
			"angryShotCount", "angrySpreadDegrees", "angryTimeScale",
			"slamEvery", "slamWhenPlayerVehicle", "slamWindupFrames", "slamRiseSpeed", "slamHeight",
			"slamTrackFrames", "slamTrackSpeed", "slamHangFrames", "slamFallSpeed", "slamRecoverFrames",
			"shockwaveSpeed", "shockwaveHalfWidth", "shockwaveHalfHeight", "shockwaveLifeFrames", "shockwaveDamage",
			"meleeClipStartup", "meleeClipActive", "meleeClipTotal", "shotClipFire", "shotClipTotal",
			"slamClipHold", "slamClipTotal", "runAnimSpeed", "model",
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
	table_["boss"] = DefaultBoss();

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
