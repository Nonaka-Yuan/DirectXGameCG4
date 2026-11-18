#include "AnimationEvents.h"

#include <fstream>

#include "externals/nlohmann/json.hpp"

#include "Base/Logger.h"

using nlohmann::json;
namespace fs = std::filesystem;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>ファイルの書き換えを見る間隔（更新の回数。0.5 秒）</summary>
		constexpr int kPollInterval = 30;

		// ===== UTF-8 の文字からパスを作る =====
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== パスを UTF-8 の文字にする =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}
	}

	//=============================================================================
	// 表を引く・読み直す
	//=============================================================================


	// ===== クリップのイベントを引く（初めてならファイルを読む） =====
	const std::vector<AnimationEvent>* AnimationEventTable::Find(const std::string& directory, const std::string& file, const std::string& clip) {
		const std::string key = directory + "/" + file;
		auto it = entries_.find(key);
		if (it == entries_.end()) {
			Entry entry;
			entry.path = ToPath(directory) / ToPath(ToUtf8(ToPath(file).stem()) + ".anim.json");
			Load(entry);
			it = entries_.emplace(key, std::move(entry)).first;
		}
		const auto found = it->second.clips.find(clip);
		return found == it->second.clips.end() ? nullptr : &found->second;
	}

	// ===== 読んだファイルの書き換えを見る =====
	void AnimationEventTable::Poll() {
		if (++pollCounter_ < kPollInterval) { return; }
		pollCounter_ = 0;
		for (auto& [key, entry] : entries_) {
			std::error_code ec;
			const fs::file_time_type time = fs::last_write_time(entry.path, ec);
			if ((ec ? fs::file_time_type{} : time) != entry.time) { Load(entry); }
		}
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== .anim.json から読む =====
	void AnimationEventTable::Load(Entry& entry) {
		// --- ファイルを開く ---
		entry.clips.clear();
		std::error_code ec;
		const fs::file_time_type time = fs::last_write_time(entry.path, ec);
		entry.time = ec ? fs::file_time_type{} : time;
		std::ifstream file(entry.path, std::ios::binary);
		if (!file) { return; } // 無ければイベントは無い

		const std::string where = "[ECS] " + ToUtf8(entry.path);
		const json j = json::parse(file, nullptr, false, true);
		if (j.is_discarded() || !j.is_object()) {
			ReportProblem(where + ": broken JSON\n");
			return;
		}
		// キーの打ち間違いは黙って鳴らなくなるので知らせる
		auto checkKeys = [&](const json& object, std::initializer_list<const char*> known, const std::string& at) {
			for (const auto& [key, value] : object.items()) {
				if (key.starts_with("_")) { continue; }
				bool ok = false;
				for (const char* k : known) { ok |= key == k; }
				if (!ok) { ReportProblem(where + ": " + at + ": unknown key \"" + key + "\"\n"); }
			}
		};
		// --- クリップごとのイベントを読む ---
		checkKeys(j, { "clips", "description" }, "top");
		if (!j.contains("clips") || !j["clips"].is_object()) {
			ReportProblem(where + ": \"clips\" (an object) is missing\n");
			return;
		}
		for (const auto& [clip, value] : j["clips"].items()) {
			if (!value.is_object()) { ReportProblem(where + ": " + clip + " must be an object\n"); continue; }
			checkKeys(value, { "events" }, clip);
			if (!value.contains("events") || !value["events"].is_array()) { continue; }
			std::vector<AnimationEvent>& events = entry.clips[clip];
			for (const json& e : value["events"]) {
				if (!e.is_object() || !e.contains("frame") || !e["frame"].is_number()) {
					ReportProblem(where + ": " + clip + ": each event needs \"frame\"\n");
					continue;
				}
				checkKeys(e, { "frame", "sound", "effect", "joint", "volume" }, clip);
				AnimationEvent event;
				event.frame = e["frame"].get<float>();
				event.sound = e.value("sound", std::string());
				event.effect = e.value("effect", std::string());
				event.joint = e.value("joint", std::string());
				event.volume = e.value("volume", 1.0f);
				if (event.sound.empty() && event.effect.empty()) { ReportProblem(where + ": " + clip + ": an event needs \"sound\" or \"effect\"\n"); }
				events.push_back(std::move(event));
			}
		}
	}
}
