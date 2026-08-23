#include "ThrusterTable.h"
#include <memory>
#include <unordered_map>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

namespace {
	/// <summary>機体名 → 設定。unordered_map なのは Acquire が返す参照を安定させるため</summary>
	std::unordered_map<std::string, std::unique_ptr<ThrusterParameters>>& Cache() {
		static std::unordered_map<std::string, std::unique_ptr<ThrusterParameters>> cache;
		return cache;
	}
}

std::string ThrusterTable::MakeFilePath(const std::string& modelName) {
	return "resources/effects/" + modelName + ".json";
}

ThrusterParameters* ThrusterTable::Acquire(const std::string& modelName) {
	auto& cache = Cache();
	auto found = cache.find(modelName);
	if (found != cache.end()) {
		return found->second.get();
	}

	// ファイルが無ければコードの既定値のまま。無くても動くようにしておく
	auto parameters = std::make_unique<ThrusterParameters>();
	ThrusterParameters::Load(*parameters, MakeFilePath(modelName));

	ThrusterParameters* result = parameters.get();
	cache.emplace(modelName, std::move(parameters));
	return result;
}

bool ThrusterTable::Save(const std::string& modelName) {
	auto& cache = Cache();
	auto found = cache.find(modelName);
	if (found == cache.end()) {
		return false;
	}
	return ThrusterParameters::Save(*found->second, MakeFilePath(modelName));
}

void ThrusterTable::Finalize() {
	Cache().clear();
}

void ThrusterTable::DrawImGui() {
#ifdef _DEBUG
	if (!ImGui::CollapsingHeader("Thruster")) {
		return;
	}

	auto& cache = Cache();
	if (cache.empty()) {
		ImGui::TextDisabled("no machine loaded");
		return;
	}

	for (auto& entry : cache) {
		const std::string& modelName = entry.first;
		ImGui::PushID(modelName.c_str());

		if (ImGui::TreeNode(modelName.c_str())) {
			// 詰めた値をその場で残せるようにしておく。手でJSONへ書き戻す作業を無くすため
			if (ImGui::Button("Save")) {
				Save(modelName);
			}
			ImGui::SameLine();
			if (ImGui::Button("Reload")) {
				ThrusterParameters::Load(*entry.second, MakeFilePath(modelName));
			}
			ImGui::SameLine();
			if (ImGui::Button("Reset")) {
				*entry.second = ThrusterParameters{};
			}
			ImGui::TextDisabled("%s", MakeFilePath(modelName).c_str());

			entry.second->DrawImGui();
			ImGui::TreePop();
		}

		ImGui::PopID();
	}
#endif
}
