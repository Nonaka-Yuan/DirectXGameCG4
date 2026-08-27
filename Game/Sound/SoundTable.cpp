#include "SoundTable.h"

#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <fstream>

using json = nlohmann::json;

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[SoundTable] " + message + "\n").c_str());
	}

	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) { target = found->get<T>(); }
	}
}

bool SoundTable::Load(SoundTable& out, const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		// 置く前でも起動できる。音が1つも無いだけ
		Warn("open failed, no sounds will play: " + filePath);
		return false;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& e) {
		Warn("parse failed (" + std::string(e.what()) + "): " + filePath);
		return false;
	}

	auto master = root.find("master");
	if (master != root.end() && master->is_object()) {
		ReadTo(*master, "se", out.seVolume);
		ReadTo(*master, "bgm", out.bgmVolume);
	}

	auto sounds = root.find("sounds");
	if (sounds == root.end() || !sounds->is_object()) {
		Warn("no \"sounds\" object in " + filePath);
		return true; // 音量だけは読めている
	}

	out.entries.clear();
	for (auto it = sounds->begin(); it != sounds->end(); ++it) {
		// 説明用のキー（_ で始まるもの）は音として扱わない
		if (!it.key().empty() && it.key()[0] == '_') {
			continue;
		}
		if (!it.value().is_object()) {
			continue;
		}

		SoundEntry entry;
		ReadTo(it.value(), "path", entry.path);
		ReadTo(it.value(), "volume", entry.volume);
		ReadTo(it.value(), "loop", entry.loop);
		ReadTo(it.value(), "maxPerFrame", entry.maxPerFrame);
		ReadTo(it.value(), "cooldownFrames", entry.cooldownFrames);
		ReadTo(it.value(), "maxDistance", entry.maxDistance);

		// カテゴリは文字列で書く。**綴り違いはSE扱い**にして、黙って落とさない
		std::string category;
		ReadTo(it.value(), "category", category);
		entry.isBgm = (category == "bgm");

		out.entries[it.key()] = entry;
	}

	return true;
}

bool SoundTable::Save(const SoundTable& table, const std::string& filePath) {
	// 既存のファイルを読んでから知っているキーだけ上書きする。
	// 白紙から組み立て直すと、JSONに書いた説明が保存のたびに消えます
	json root;
	{
		std::ifstream existing(filePath);
		if (existing.is_open()) {
			try { existing >> root; } catch (const json::exception&) { root = json::object(); }
		}
		if (!root.is_object()) { root = json::object(); }
	}

	root["master"] = json{
		{ "se", table.seVolume },
		{ "bgm", table.bgmVolume },
	};

	json sounds = root.contains("sounds") && root["sounds"].is_object()
		? root["sounds"]
		: json::object();

	for (const auto& [id, entry] : table.entries) {
		sounds[id] = json{
			{ "path", entry.path },
			{ "volume", entry.volume },
			{ "loop", entry.loop },
			{ "category", entry.isBgm ? "bgm" : "se" },
			{ "maxPerFrame", entry.maxPerFrame },
			{ "cooldownFrames", entry.cooldownFrames },
			{ "maxDistance", entry.maxDistance },
		};
	}
	root["sounds"] = sounds;

	std::ofstream file(filePath);
	if (!file.is_open()) {
		Warn("failed to open " + filePath + " for writing");
		return false;
	}
	file << root.dump(2) << std::endl;
	return true;
}
