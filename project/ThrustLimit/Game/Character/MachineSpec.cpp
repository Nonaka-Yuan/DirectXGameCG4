#include "MachineSpec.h"

#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <fstream>
#include <memory>
#include <unordered_map>

using json = nlohmann::json;

namespace {
	/// <summary>機体名 → 寸法。unique_ptr なのは Acquire が返すポインタを安定させるため</summary>
	std::unordered_map<std::string, std::unique_ptr<MachineSpec>>& SpecCache() {
		static std::unordered_map<std::string, std::unique_ptr<MachineSpec>> cache;
		return cache;
	}

	void Warn(const std::string& message) {
		OutputDebugStringA(("[MachineTable] " + message + "\n").c_str());
	}

	/// <summary>キーが無ければ既定値を残す</summary>
	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) {
			target = found->get<T>();
		}
	}

	void Load(MachineSpec& spec, const std::string& filePath) {
		std::ifstream file(filePath);
		if (!file.is_open()) {
			// 機体を追加した直後などJSONがまだ無い状態でも起動できるようにしておく。
			// 既定値は OO_Frame の値なので、地上機ならこのままでもだいたい正しく動く
			Warn("open failed, using defaults: " + filePath);
			return;
		}

		json root;
		try {
			file >> root;
		} catch (const json::exception& e) {
			Warn("parse failed (" + std::string(e.what()) + "): " + filePath);
			return;
		}

		ReadTo(root, "actions", spec.actions);
		ReadTo(root, "effects", spec.effects);
		ReadTo(root, "centerHeight", spec.centerHeight);
		ReadTo(root, "hitRadius", spec.hitRadius);
		ReadTo(root, "floatHeight", spec.floatHeight);
		ReadTo(root, "modelOffsetY", spec.modelOffsetY);
		ReadTo(root, "modelYawOffset", spec.modelYawOffset);
		ReadTo(root, "maxHp", spec.maxHp);
		ReadTo(root, "explosionScale", spec.explosionScale);
		ReadTo(root, "faceAimWhileActing", spec.faceAimWhileActing);
		ReadTo(root, "thrusterJoint", spec.thrusterJoint);
	}
}

const MachineSpec* MachineTable::Acquire(const std::string& modelName) {
	auto& cache = SpecCache();
	auto found = cache.find(modelName);
	if (found != cache.end()) {
		return found->second.get();
	}

	auto spec = std::make_unique<MachineSpec>();
	Load(*spec, "resources/machines/" + modelName + ".json");

	// 参照キーが空なら機体IDで埋める。ここで潰しておけば、
	// 技表や噴射を引く側が毎回フォールバックを書かずに済む
	if (spec->actions.empty()) {
		spec->actions = modelName;
	}
	if (spec->effects.empty()) {
		spec->effects = modelName;
	}

	const MachineSpec* result = spec.get();
	cache.emplace(modelName, std::move(spec));
	return result;
}

void MachineTable::Finalize() {
	SpecCache().clear();
}
