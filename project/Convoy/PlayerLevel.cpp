#include "PlayerLevel.h"
#include "EwanEngine.h"
#include "externals/nlohmann/json.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[PlayerLevel] " + message + "\n").c_str());
	}

	template <typename T>
	void Read(const nlohmann::json& json, const char* key, T& value) {
		if (json.contains(key)) {
			value = json[key].get<T>();
		}
	}

	/// <summary>base + (level - 1) × perLevel を切り捨て</summary>
	int DamageAt(int level, int base, float perLevel) {
		return base + static_cast<int>(std::floor(static_cast<float>(level - 1) * perLevel));
	}
}

void PlayerLevel::Load(const std::string& path) {
	path_ = path;
	std::ifstream file(path);
	if (!file.is_open()) {
		Warn("missing file " + path + ". using built-in values");
		return;
	}
	try {
		nlohmann::json json;
		file >> json;
		Read(json, "expPerLevel", expPerLevel_);
		Read(json, "maxLevel", maxLevel_);
		Read(json, "bulletDamageBase", bulletDamageBase_);
		Read(json, "bulletDamagePerLevel", bulletDamagePerLevel_);
		Read(json, "rushDamageBase", rushDamageBase_);
		Read(json, "rushDamagePerLevel", rushDamagePerLevel_);
		Read(json, "resetOnDeath", resetOnDeath_);

		// 打ち間違えたキーは黙って無視されるので知らせる（"_" で始まるキーはメモ書き用）
		static const std::set<std::string> kKnownKeys = {
			"expPerLevel", "maxLevel", "bulletDamageBase", "bulletDamagePerLevel",
			"rushDamageBase", "rushDamagePerLevel", "resetOnDeath",
		};
		for (auto it = json.begin(); it != json.end(); ++it) {
			if (!it.key().starts_with("_") && !kKnownKeys.contains(it.key())) {
				Warn("unknown key '" + it.key() + "' (typo?)");
			}
		}
	} catch (const nlohmann::json::exception& e) {
		Warn("broken file " + path + ": " + e.what());
	}
	expPerLevel_ = (std::max)(1, expPerLevel_);
	maxLevel_ = (std::max)(1, maxLevel_);
	level_ = (std::min)(level_, maxLevel_);
}

void PlayerLevel::Reset() {
	level_ = 1;
	exp_ = 0;
	levelUpTimer_ = 0;
}

void PlayerLevel::SetLevel(int level) {
	Reset();
	level_ = std::clamp(level, 1, maxLevel_);
}

bool PlayerLevel::AddExp(int exp) {
	if (IsMaxLevel() || exp <= 0) {
		return false;
	}
	exp_ += exp;
	bool leveledUp = false;
	while (exp_ >= expPerLevel_ && !IsMaxLevel()) {
		exp_ -= expPerLevel_;
		++level_;
		leveledUp = true;
	}
	if (IsMaxLevel()) {
		exp_ = 0;
	}
	if (leveledUp) {
		levelUpTimer_ = kLevelUpFlashFrames;
	}
	return leveledUp;
}

void PlayerLevel::Update() {
	if (levelUpTimer_ > 0) {
		--levelUpTimer_;
	}
}

int PlayerLevel::GetBulletDamage() const {
	return DamageAt(level_, bulletDamageBase_, bulletDamagePerLevel_);
}

int PlayerLevel::GetRushDamage() const {
	return DamageAt(level_, rushDamageBase_, rushDamagePerLevel_);
}

float PlayerLevel::GetLevelUpFlash() const {
	return static_cast<float>(levelUpTimer_) / static_cast<float>(kLevelUpFlashFrames);
}

void PlayerLevel::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Level");
	ImGui::Text("level = %d / %d  exp = %d / %d", level_, maxLevel_, exp_, expPerLevel_);
	ImGui::Text("bullet damage = %d  rush damage = %d", GetBulletDamage(), GetRushDamage());
	if (ImGui::Button("Level up")) {
		AddExp(expPerLevel_ - exp_);
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset level")) {
		Reset();
	}
	ImGui::DragInt("Exp per level", &expPerLevel_, 1, 1, 100);
	ImGui::DragInt("Max level", &maxLevel_, 1, 1, 99);
	ImGui::DragInt("Bullet damage base", &bulletDamageBase_, 1, 0, 99);
	ImGui::DragFloat("Bullet damage per level", &bulletDamagePerLevel_, 0.05f, 0.0f, 10.0f);
	ImGui::DragInt("Rush damage base", &rushDamageBase_, 1, 0, 99);
	ImGui::DragFloat("Rush damage per level", &rushDamagePerLevel_, 0.05f, 0.0f, 10.0f);
	ImGui::Checkbox("Reset on death", &resetOnDeath_);
	if (ImGui::Button("Reload level.json")) {
		Load(path_);
	}
	ImGui::End();
	expPerLevel_ = (std::max)(1, expPerLevel_);
	level_ = (std::min)(level_, maxLevel_);
#endif
}
