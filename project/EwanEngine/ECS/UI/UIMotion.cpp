#include "UIMotion.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <unordered_map>

#include "ECS/EditorLabels.h"
#include "ECS/GameClock.h"
#include "ECS/InspectContext.h"
#include "ECS/World.h"
#include "ECS/Audio/GameAudio.h"
#include "Base/Logger.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
namespace fs = std::filesystem;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		/// <summary>1 フレーム（キーを frames で書いたとき）</summary>
		constexpr float kFrameSeconds = kFixedDeltaTime;
		constexpr int kMaxDepth = 64;

		// ===== 値の種類ごとの数の個数 =====
		int FloatCount(UIChannel::Kind kind) {
			switch (kind) {
			case UIChannel::Kind::Float: return 1;
			case UIChannel::Kind::Vector2: return 2;
			case UIChannel::Kind::Color: return 4;
			default: return 0;
			}
		}

		// ===== チャンネルの数の並びを指す =====
		/// <summary>見た目の値の、そのチャンネルの数の並び（数でないチャンネルは nullptr）</summary>
		float* Floats(UIShown& s, UIChannel::Id id) {
			switch (id) {
			case UIChannel::Id::Position: return &s.position.x;
			case UIChannel::Id::Size: return &s.size.x;
			case UIChannel::Id::Pivot: return &s.pivot.x;
			case UIChannel::Id::Scale: return &s.scale.x;
			case UIChannel::Id::Opacity: return &s.opacity;
			case UIChannel::Id::ImageColor: return &s.imageColor.x;
			case UIChannel::Id::FillAmount: return &s.fillAmount;
			case UIChannel::Id::LabelColor: return &s.labelColor.x;
			case UIChannel::Id::ShadowColor: return &s.shadowColor.x;
			case UIChannel::Id::FontSize: return &s.fontSize;
			default: return nullptr;
			}
		}

		// ===== チャンネルの数の並びを指す（読むだけ） =====
		const float* Floats(const UIShown& s, UIChannel::Id id) { return Floats(const_cast<UIShown&>(s), id); } // 書く版を使い回す（返すのは const なので書き換えない）

		// ===== 名前が合うか =====
		/// <summary>"Title#2" も "Title" として見る（プレハブの付け直しの名前）</summary>
		bool NameMatches(const std::string& name, const std::string& wanted) {
			return name == wanted || (name.size() > wanted.size() && name.starts_with(wanted) && name[wanted.size()] == '#');
		}

		// ===== 時刻を読む =====
		/// <summary>秒かフレームで書いた時刻（"seconds" / "frames"）。無ければ false</summary>
		bool ReadTime(const json& j, float& out) {
			if (j.contains("seconds") && j["seconds"].is_number()) { out = j["seconds"].get<float>(); return true; }
			if (j.contains("frames") && j["frames"].is_number()) { out = j["frames"].get<float>() * kFrameSeconds; return true; }
			return false;
		}

		// ===== 報告した問題の控え =====
		std::set<std::string>& Reported() {
			static std::set<std::string> reported;
			return reported;
		}

		// ===== 同じ問題は1回だけ報告する =====
		void ReportOnce(const std::string& key, const std::string& message) {
			// insert の second は「新しく入ったか」（前に入っていたら false で、報告しない）
			if (Reported().insert(key).second) { ReportProblem(message); }
		}

		uint64_t g_sequence = 0;

		// ===== 親も含めて見えているか =====
		bool EffectiveVisible(World& world, const Entity& entity) {
			const Entity* e = &entity;
			for (int depth = 0; e && depth < kMaxDepth; ++depth) {
				const UIRectComponent* rect = e->Get<UIRectComponent>();
				if (!rect) { break; }
				if (!rect->visible) { return false; }
				if (rect->parent.empty()) { break; }
				const Entity* parent = world.FindByName(rect->parent);
				e = parent == e ? nullptr : parent;
			}
			return true;
		}

		// ===== トラックごとの対象を探す =====
		void ResolveTargets(World& world, Entity& root, UIMotionPlaying& playing) {
			playing.targets.clear();
			for (const UIMotionAsset::Track& track : playing.asset->tracks) {
				Entity* target = UIMotions::FindTarget(world, root, track.target);
				if (!target) {
					ReportOnce("target:" + playing.name + "|" + root.GetName() + "|" + track.target,
						"[UI] motion " + playing.name + ": no UI \"" + track.target + "\" under " + root.GetName() + " (target is a child name path like Panel/Title)");
				}
				playing.targets.push_back(target ? target->GetId() : kInvalidEntity);
			}
		}
	}

	//=============================================================================
	// 動きのデータ（UIMotionAsset）
	//=============================================================================


	// ===== チャンネルの既定の重ね方 =====
	UIMotionAsset::Mode UIMotionAsset::DefaultMode(UIChannel::Id channel) {
		switch (channel) {
		case UIChannel::Id::Position: case UIChannel::Id::Size: case UIChannel::Id::Pivot: return Mode::Add;
		case UIChannel::Id::Scale: case UIChannel::Id::Opacity: case UIChannel::Id::ImageColor:
		case UIChannel::Id::LabelColor: case UIChannel::Id::ShadowColor: return Mode::Multiply;
		default: return Mode::Set;
		}
	}

	// ===== 重ね方の名前 =====
	const char* UIMotionAsset::ModeName(Mode mode) {
		switch (mode) {
		case Mode::Add: return "add";
		case Mode::Multiply: return "multiply";
		default: return "set";
		}
	}

	// ===== JSON から値を読む =====
	UIMotionAsset::Value UIMotionAsset::FromJson(UIChannel::Id channel, const json& j, bool& ok) {
		Value value;
		UIShown probe;
		ok = UIChannel::Apply(probe, channel, j);
		if (!ok) { return value; }
		const UIChannel::Kind kind = UIChannel::Get(channel).kind;
		if (kind == UIChannel::Kind::Float) { value.v[0] = j.get<float>(); }
		else if (kind == UIChannel::Kind::Vector2 || kind == UIChannel::Kind::Color) {
			for (size_t i = 0; i < j.size(); ++i) { value.v[i] = j[i].get<float>(); }
		} else if (kind == UIChannel::Kind::Bool) { value.flag = j.get<bool>(); }
		else { value.text = j.get<std::string>(); }
		return value;
	}

	// ===== 値を JSON に書く =====
	json UIMotionAsset::ToJson(UIChannel::Id channel, const Value& value) {
		switch (UIChannel::Get(channel).kind) {
		case UIChannel::Kind::Float: return value.v[0];
		case UIChannel::Kind::Vector2: return json::array({ value.v[0], value.v[1] });
		case UIChannel::Kind::Color: return json::array({ value.v[0], value.v[1], value.v[2], value.v[3] });
		case UIChannel::Kind::Bool: return value.flag;
		default: return value.text;
		}
	}

	// ===== 動きを JSON から読む =====
	std::shared_ptr<UIMotionAsset> UIMotionAsset::Parse(const json& j, const std::string& name, std::vector<std::string>& problems) {
		// --- 形と知らないキーを確かめる ---
		auto asset = std::make_shared<UIMotionAsset>();
		asset->name = name;
		if (!j.is_object()) {
			problems.push_back("a motion must be a JSON object");
			return asset;
		}
		static const std::set<std::string> kKeys = { "lengthSeconds", "lengthFrames", "loop", "gameTime", "hold", "tracks", "sounds" };
		for (const auto& [key, value] : j.items()) {
			if (!kKeys.contains(key)) { problems.push_back("unknown key \"" + key + "\""); }
		}

		// --- 長さと流し方 ---
		float length = -1.0f;
		if (j.contains("lengthSeconds") && j["lengthSeconds"].is_number()) { length = j["lengthSeconds"].get<float>(); }
		else if (j.contains("lengthFrames") && j["lengthFrames"].is_number()) { length = j["lengthFrames"].get<float>() * kFrameSeconds; }
		asset->loop = j.value("loop", false);
		asset->gameTime = j.value("gameTime", false);
		asset->hold = j.value("hold", false);

		// --- トラックとキー ---
		float lastTime = 0.0f;
		if (j.contains("tracks")) {
			if (!j["tracks"].is_array()) { problems.push_back("\"tracks\" must be an array"); }
			else {
				for (size_t t = 0; t < j["tracks"].size(); ++t) {
					const json& tj = j["tracks"][t];
					const std::string where = "tracks[" + std::to_string(t) + "]";
					if (!tj.is_object()) { problems.push_back(where + " must be an object"); continue; }
					for (const auto& [key, value] : tj.items()) {
						if (key != "target" && key != "value" && key != "mode" && key != "keys") { problems.push_back(where + ": unknown key \"" + key + "\""); }
					}
					const UIChannel::Info* info = tj.contains("value") && tj["value"].is_string() ? UIChannel::Find(tj["value"].get<std::string>()) : nullptr;
					if (!info) { problems.push_back(where + ": \"value\" must be a value name like UIRect.scale (got " + tj.value("value", json()).dump() + ")"); continue; }
					Track track;
					track.target = tj.value("target", std::string());
					track.channel = info->id;
					track.mode = DefaultMode(info->id);
					if (tj.contains("mode")) {
						const std::string mode = tj.value("mode", std::string());
						const bool numeric = FloatCount(info->kind) > 0;
						if (mode == "set") { track.mode = Mode::Set; }
						else if (mode == "add" && numeric) { track.mode = Mode::Add; }
						else if (mode == "multiply" && numeric) { track.mode = Mode::Multiply; }
						else { problems.push_back(where + ": mode must be add / multiply / set (add and multiply only for numbers); got \"" + mode + "\""); }
					}
					if (tj.contains("keys") && tj["keys"].is_array()) {
						for (size_t k = 0; k < tj["keys"].size(); ++k) {
							const json& kj = tj["keys"][k];
							const std::string at = where + ".keys[" + std::to_string(k) + "]";
							Key key;
							if (!kj.is_object() || !ReadTime(kj, key.seconds)) { problems.push_back(at + " needs \"seconds\" or \"frames\""); continue; }
							bool ok = false;
							key.value = FromJson(info->id, kj.value("value", json()), ok);
							if (!ok) { problems.push_back(at + ": wrong value for " + info->name + ": " + kj.value("value", json()).dump()); continue; }
							key.ease = kj.value("ease", std::string("linear"));
							if (!UIEase::IsKnown(key.ease)) { problems.push_back(at + ": unknown ease \"" + key.ease + "\""); key.ease = "linear"; }
							lastTime = (std::max)(lastTime, key.seconds);
							track.keys.push_back(std::move(key));
						}
					}
					// stable_sort は同じ時刻のキーの並びを書いた順のまま残す
					std::stable_sort(track.keys.begin(), track.keys.end(), [](const Key& a, const Key& b) { return a.seconds < b.seconds; });
					asset->tracks.push_back(std::move(track));
				}
			}
		}

		// --- 音 ---
		if (j.contains("sounds") && j["sounds"].is_array()) {
			for (size_t i = 0; i < j["sounds"].size(); ++i) {
				const json& sj = j["sounds"][i];
				Sound sound;
				if (!sj.is_object() || !ReadTime(sj, sound.seconds) || !sj.contains("sound") || !sj["sound"].is_string()) {
					problems.push_back("sounds[" + std::to_string(i) + "] needs \"seconds\" (or \"frames\") and \"sound\"");
					continue;
				}
				sound.sound = sj["sound"].get<std::string>();
				sound.volume = sj.value("volume", 1.0f);
				lastTime = (std::max)(lastTime, sound.seconds);
				asset->sounds.push_back(std::move(sound));
			}
		}
		asset->lengthSeconds = length >= 0.0f ? length : lastTime;
		return asset;
	}

	// ===== 動きを JSON に書く =====
	json UIMotionAsset::ToJson() const {
		// --- 長さと流し方 ---
		json j = { { "lengthSeconds", lengthSeconds } };
		if (loop) { j["loop"] = true; }
		if (gameTime) { j["gameTime"] = true; }
		if (hold) { j["hold"] = true; }

		// --- トラックとキー ---
		json tracksJson = json::array();
		for (const Track& track : tracks) {
			json tj = json::object();
			if (!track.target.empty()) { tj["target"] = track.target; }
			tj["value"] = UIChannel::Get(track.channel).name;
			if (track.mode != DefaultMode(track.channel)) { tj["mode"] = ModeName(track.mode); }
			json keys = json::array();
			for (const Key& key : track.keys) {
				json kj = { { "seconds", key.seconds }, { "value", ToJson(track.channel, key.value) } };
				if (key.ease != "linear") { kj["ease"] = key.ease; }
				keys.push_back(std::move(kj));
			}
			tj["keys"] = std::move(keys);
			tracksJson.push_back(std::move(tj));
		}
		j["tracks"] = std::move(tracksJson);

		// --- 音 ---
		if (!sounds.empty()) {
			json soundsJson = json::array();
			for (const Sound& s : sounds) {
				json sj = { { "seconds", s.seconds }, { "sound", s.sound } };
				if (s.volume != 1.0f) { sj["volume"] = s.volume; }
				soundsJson.push_back(std::move(sj));
			}
			j["sounds"] = std::move(soundsJson);
		}
		return j;
	}

	// ===== トラックの t 秒の値 =====
	UIMotionAsset::Value UIMotionAsset::Evaluate(const Track& track, float seconds) {
		if (track.keys.empty()) { return {}; }
		if (seconds <= track.keys.front().seconds) { return track.keys.front().value; }
		if (seconds >= track.keys.back().seconds) { return track.keys.back().value; }
		// seconds をはさむ2つのキー a・b を探し、a の緩急を掛けた割合で混ぜる（混ぜられない値は終わりで切り替える）
		size_t i = 0;
		while (i + 1 < track.keys.size() && track.keys[i + 1].seconds <= seconds) { ++i; }
		const Key& a = track.keys[i];
		const Key& b = track.keys[i + 1];
		const float span = b.seconds - a.seconds;
		const float f = span > 0.0f ? (seconds - a.seconds) / span : 1.0f;
		const float e = UIEase::Evaluate(a.ease, f);
		if (!UIChannel::Get(track.channel).interpolate) { return e >= 1.0f ? b.value : a.value; }
		Value v = a.value;
		for (int c = 0; c < 4; ++c) { v.v[c] = a.value.v[c] + (b.value.v[c] - a.value.v[c]) * e; }
		return v;
	}

	// ===== 値を見た目の値へ重ねる =====
	void UIMotionAsset::ApplyTo(UIShown& shown, UIChannel::Id channel, Mode mode, const Value& value) {
		const int count = FloatCount(UIChannel::Get(channel).kind);
		if (float* f = Floats(shown, channel); f && count > 0) {
			for (int c = 0; c < count; ++c) {
				if (mode == Mode::Add) { f[c] += value.v[c]; }
				else if (mode == Mode::Multiply) { f[c] *= value.v[c]; }
				else { f[c] = value.v[c]; }
			}
			return;
		}
		switch (channel) {
		case UIChannel::Id::Visible: shown.visible = value.flag; break;
		case UIChannel::Id::Texture: shown.texture = value.text; break;
		case UIChannel::Id::Text: shown.text = value.text; break;
		default: break;
		}
	}

	// ===== 欲しい見た目をキーの値に直す =====
	UIMotionAsset::Value UIMotionAsset::Relative(UIChannel::Id channel, Mode mode, const UIShown& wanted, const UIShown& authored) {
		Value v;
		const int count = FloatCount(UIChannel::Get(channel).kind);
		const float* w = Floats(wanted, channel);
		const float* a = Floats(authored, channel);
		if (w && a && count > 0) {
			for (int c = 0; c < count; ++c) {
				if (mode == Mode::Add) { v.v[c] = w[c] - a[c]; }
				else if (mode == Mode::Multiply) { v.v[c] = std::abs(a[c]) > 1e-6f ? w[c] / a[c] : 1.0f; }
				else { v.v[c] = w[c]; }
			}
			return v;
		}
		v.flag = wanted.visible;
		v.text = channel == UIChannel::Id::Texture ? wanted.texture : wanted.text;
		return v;
	}

	// ===== 何もしない値 =====
	UIMotionAsset::Value UIMotionAsset::Identity(UIChannel::Id channel, Mode mode, const UIShown& authored) {
		Value v;
		const int count = FloatCount(UIChannel::Get(channel).kind);
		if (mode == Mode::Multiply) { for (int c = 0; c < count; ++c) { v.v[c] = 1.0f; } return v; }
		if (mode == Mode::Add) { return v; }
		return Relative(channel, Mode::Set, authored, authored);
	}

	//=============================================================================
	// 動きの表（UIMotionLibrary）
	//=============================================================================


	namespace UIMotionLibrary {
		namespace {
			// ===== UTF-8 の文字列をパスに =====
			fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

			// ===== パスを UTF-8 の文字列に =====
			std::string ToUtf8(const fs::path& path) {
				const std::u8string s = path.generic_u8string();
				return std::string(s.begin(), s.end());
			}

			struct Cached {
				std::string path;
				fs::file_time_type writeTime{};
				std::shared_ptr<const UIMotionAsset> asset;
			};

			// ===== 読んだ動きの控え =====
			std::unordered_map<std::string, Cached>& Cache() {
				static std::unordered_map<std::string, Cached> cache;
				return cache;
			}

			// ===== 見つからなかった名前の控え =====
			std::set<std::string>& Missing() {
				static std::set<std::string> missing;
				return missing;
			}

			// ===== フォルダの中の動きのファイル（名前 → パス） =====
			std::map<std::string, std::string> Files() {
				std::map<std::string, std::string> files;
				std::error_code ec;
				const fs::path root = ToPath(kFolder);
				if (!fs::is_directory(root, ec)) { return files; }
				const std::string extension = kExtension;
				for (const auto& file : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
					if (!file.is_regular_file()) { continue; }
					const std::string fileName = ToUtf8(file.path().filename());
					if (fileName.size() <= extension.size() || !fileName.ends_with(extension)) { continue; }
					files.emplace(fileName.substr(0, fileName.size() - extension.size()), std::string(kFolder) + "/" + ToUtf8(fs::relative(file.path(), root, ec)));
				}
				return files;
			}

			// ===== ファイルを読む =====
			std::shared_ptr<const UIMotionAsset> Load(const std::string& name, const std::string& path) {
				std::ifstream file(ToPath(path), std::ios::binary);
				if (!file) { ReportProblem("[UI] cannot open motion " + path); return nullptr; }
				const json j = json::parse(file, nullptr, false, true);
				if (j.is_discarded()) { ReportProblem("[UI] broken JSON: " + path); return nullptr; }
				std::vector<std::string> problems;
				auto asset = UIMotionAsset::Parse(j, name, problems);
				for (const std::string& p : problems) { ReportProblem("[UI] motion " + name + ": " + p + " (" + path + ")"); }
				return asset;
			}
		}

		// ===== 動きの名前の一覧 =====
		std::vector<std::string> List() {
			std::vector<std::string> names;
			for (const auto& [name, path] : Files()) { names.push_back(name); }
			return names;
		}

		// ===== 名前のファイルのパス =====
		std::string PathOf(const std::string& name) {
			const auto files = Files();
			if (auto it = files.find(name); it != files.end()) { return it->second; }
			return std::string(kFolder) + "/" + name + kExtension;
		}

		// ===== 名前で引く（初めてなら読む） =====
		std::shared_ptr<const UIMotionAsset> Get(const std::string& name) {
			auto& cache = Cache();
			if (auto it = cache.find(name); it != cache.end()) { return it->second.asset; }
			if (Missing().contains(name)) { return nullptr; }
			const auto files = Files();
			auto found = files.find(name);
			if (found == files.end()) {
				Missing().insert(name);
				ReportProblem("[UI] motion not found: " + name + " (no " + name + kExtension + " under " + kFolder + ")");
				return nullptr;
			}
			Cached cached;
			cached.path = found->second;
			std::error_code ec;
			cached.writeTime = fs::last_write_time(ToPath(cached.path), ec);
			cached.asset = Load(name, cached.path);
			return cache.emplace(name, std::move(cached)).first->second.asset;
		}

		// ===== 書き換えを見て読み直す =====
		bool Poll() {
			using Clock = std::chrono::steady_clock;
			static Clock::time_point last{};
			const Clock::time_point now = Clock::now();
			if (now - last < std::chrono::milliseconds(500)) { return false; }
			last = now;
			bool reloaded = false;
			for (auto& [name, cached] : Cache()) {
				std::error_code ec;
				const fs::file_time_type time = fs::last_write_time(ToPath(cached.path), ec);
				if (ec || time == cached.writeTime) { continue; }
				cached.writeTime = time;
				if (auto asset = Load(name, cached.path)) { cached.asset = asset; reloaded = true; }
			}
			return reloaded;
		}

		// ===== 名前を忘れる =====
		void Forget(const std::string& name) {
			Cache().erase(name);
			Missing().erase(name);
		}
	}

	//=============================================================================
	// UIMotion 部品
	//=============================================================================


	// ===== JSON から読む =====
	void UIMotionComponent::Load(const json& j) {
		show = j.value("show", show);
		hide = j.value("hide", hide);
		if (j.contains("states") && j["states"].is_object()) {
			states.clear();
			for (const auto& [state, motion] : j["states"].items()) {
				if (motion.is_string()) { states[state] = motion.get<std::string>(); }
			}
		}
	}

	// ===== JSON に書く =====
	json UIMotionComponent::Save() const {
		json s = json::object();
		for (const auto& [state, motion] : states) { s[state] = motion; }
		return { { "show", show }, { "hide", hide }, { "states", s } };
	}

	// ===== Inspector の欄 =====
	void UIMotionComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 出たとき・消すとき ---
		const std::vector<std::string> names = UIMotionLibrary::List();
		auto motionCombo = [&](const char* label, std::string& value) {
			if (ImGui::BeginCombo(label, value.empty() ? "（なし）" : value.c_str())) {
				if (ImGui::Selectable("（なし）", value.empty())) { value.clear(); }
				for (const std::string& name : names) {
					if (ImGui::Selectable(name.c_str(), name == value)) { value = name; }
				}
				ImGui::EndCombo();
			}
		};
		motionCombo(EditorLabels::Label("show"), show);
		EditorLabels::Help("show");
		motionCombo(EditorLabels::Label("hide"), hide);
		EditorLabels::Help("hide");

		// --- 状態に入ったとき ---
		ImGui::TextDisabled("状態に入ったときに流す");
		std::string removeState;
		for (auto& [state, motion] : states) {
			ImGui::PushID(state.c_str());
			motionCombo(state.c_str(), motion);
			ImGui::SameLine();
			if (ImGui::SmallButton("外す")) { removeState = state; }
			ImGui::PopID();
		}
		if (!removeState.empty()) { states.erase(removeState); }

		// --- 状態を足す ---
		if (ImGui::BeginCombo("##addState", "+ 状態を足す")) {
			std::vector<std::string> candidates;
			for (const char* s : UIStatesComponent::BuiltinStates()) { candidates.push_back(s); }
			candidates.push_back("normal");
			if (const Entity* entity = InspectContext::entity) {
				if (const UIStatesComponent* uiStates = entity->Get<UIStatesComponent>()) {
					for (const auto& [name, state] : uiStates->states) {
						if (std::find(candidates.begin(), candidates.end(), name) == candidates.end()) { candidates.push_back(name); }
					}
				}
			}
			for (const std::string& candidate : candidates) {
				if (states.contains(candidate)) { continue; }
				if (ImGui::Selectable(candidate.c_str())) { states[candidate] = names.empty() ? std::string() : names.front(); }
			}
			ImGui::EndCombo();
		}
		ImGui::TextDisabled("動きは %s/ の .uimotion.json（UI パネルのタイムラインで作る）", UIMotionLibrary::kFolder);
#endif
	}

	//=============================================================================
	// 流す（UIMotions）
	//=============================================================================


	namespace UIMotions {
		// ===== 子の名前の道筋で探す =====
		Entity* FindTarget(World& world, Entity& root, const std::string& path) {
			Entity* current = &root;
			size_t begin = 0;
			while (current && begin < path.size()) {
				size_t end = path.find('/', begin);
				if (end == std::string::npos) { end = path.size(); }
				const std::string segment = path.substr(begin, end - begin);
				begin = end + 1;
				if (segment.empty()) { continue; }
				Entity* found = nullptr;
				const std::string parentName = current->GetName();
				world.ForEach<UIRectComponent>([&](Entity& e, UIRectComponent& rect) {
					if (!found && rect.parent == parentName && NameMatches(e.GetName(), segment)) { found = &e; }
				});
				current = found;
			}
			return current;
		}

		// ===== 動きを流す =====
		bool Play(World& world, Entity& entity, const std::string& name, bool restart, bool hide) {
			UIRectComponent* rect = entity.Get<UIRectComponent>();
			if (!rect) { return false; }
			std::shared_ptr<const UIMotionAsset> asset = UIMotionLibrary::Get(name);
			if (!asset) { return false; }
			auto& motions = rect->runtime.motions;
			for (auto it = motions.begin(); it != motions.end(); ++it) {
				if (it->name != name) { continue; }
				if (!restart) {
					it->hide = it->hide || hide;
					return true;
				}
				motions.erase(it);
				break;
			}
			UIMotionPlaying playing;
			playing.name = name;
			playing.asset = asset;
			playing.sequence = ++g_sequence;
			playing.hide = hide;
			ResolveTargets(world, entity, playing);
			motions.push_back(std::move(playing));
			return true;
		}

		// ===== 動きをやめる =====
		bool Stop(Entity& entity, const std::string& name) {
			UIRectComponent* rect = entity.Get<UIRectComponent>();
			if (!rect) { return false; }
			// erase_if は条件に合う要素を全部取り除き、取り除いた数を返す
			return std::erase_if(rect->runtime.motions, [&](const UIMotionPlaying& p) { return p.name == name; }) > 0;
		}

		// ===== 見せる =====
		void Show(Entity& entity) {
			UIRectComponent* rect = entity.Get<UIRectComponent>();
			if (!rect) { return; }
			std::erase_if(rect->runtime.motions, [](const UIMotionPlaying& p) { return p.hide; });
			rect->visible = true;
		}

		// ===== 隠す（hide の動きがあれば流し終えてから） =====
		void Hide(World& world, Entity& entity) {
			UIRectComponent* rect = entity.Get<UIRectComponent>();
			if (!rect) { return; }
			const UIMotionComponent* motion = entity.Get<UIMotionComponent>();
			if (rect->visible && motion && !motion->hide.empty() && Play(world, entity, motion->hide, true, true)) { return; }
			rect->visible = false;
		}

		// ===== 決まった時に流す・進める =====
		void Update(World& world, float dt) {
			// --- 動きのファイルが書き換わったら、流れている物も新しい中身で ---
			if (UIMotionLibrary::Poll()) {
				world.ForEach<UIRectComponent>([&](Entity& entity, UIRectComponent& rect) {
					for (UIMotionPlaying& p : rect.runtime.motions) {
						if (auto asset = UIMotionLibrary::Get(p.name)) {
							p.asset = asset;
							ResolveTargets(world, entity, p);
						}
					}
				});
			}

			// --- 決まった時に流す（再生中だけ。止めている間に編集で出し入れしても流れない） ---
			const bool simulating = world.IsSimulating();
			world.ForEach<UIMotionComponent>([&](Entity& entity, UIMotionComponent& component) {
				auto& rt = component.runtime;
				if (!simulating || !entity.Has<UIRectComponent>()) {
					rt.known = false;
					return;
				}
				const bool visible = EffectiveVisible(world, entity);
				const std::string state = UIStates::StateOf(world, entity);
				if (!rt.known) {
					// 再生を始めた最初の刻み: 見えている物は「出た」ことにする（入場）
					rt.known = true;
					rt.wasVisible = false;
					rt.lastState = state;
				}
				if (visible && !rt.wasVisible && !component.show.empty()) { Play(world, entity, component.show, true); }
				rt.wasVisible = visible;
				if (state != rt.lastState) {
					if (auto it = component.states.find(state); it != component.states.end() && !it->second.empty()) { Play(world, entity, it->second, true); }
					rt.lastState = state;
				}
			});

			// --- 進める・音・終わり ---
			world.ForEach<UIRectComponent>([&](Entity&, UIRectComponent& rect) {
				auto& motions = rect.runtime.motions;
				if (motions.empty()) { return; }
				for (UIMotionPlaying& p : motions) {
					if (p.finished || !p.asset) { continue; }
					const float step = p.asset->gameTime ? world.Clock().DeltaTime() : dt;
					const float previous = p.time;
					p.time += step;
					if (simulating && step > 0.0f) {
						for (const UIMotionAsset::Sound& sound : p.asset->sounds) {
							// この刻みで音の時刻をまたいだか（0 秒の音は、流し始めの刻みで鳴らす）
							const bool crossed = (previous < sound.seconds || (previous == 0.0f && sound.seconds == 0.0f)) && sound.seconds <= p.time;
							if (!crossed) { continue; }
							GameAudio::PlayOptions options;
							options.volume = sound.volume;
							GameAudio::Play(sound.sound, options);
						}
					}
					const float length = p.asset->lengthSeconds;
					if (p.time >= length) {
						if (p.asset->loop && length > 0.0f) {
							p.time = std::fmod(p.time, length);
						} else {
							p.time = length;
							p.finished = true;
						}
					}
				}
				// 終わった物: hide なら消す。hold でなければ外す（保存してある値に戻る）
				for (const UIMotionPlaying& p : motions) {
					if (p.finished && p.hide) { rect.visible = false; }
				}
				std::erase_if(motions, [](const UIMotionPlaying& p) { return p.finished && (p.hide || !p.asset || !p.asset->hold); });
			});
		}

		// ===== 状態と動きを重ねた見た目の値を作る =====
		void Compose(World& world) {
			// --- 見た目の値の入れ物（初めて触る物は、状態を重ねた値か保存してある値から） ---
			std::unordered_map<EntityId, UIShown> shown;
			auto at = [&](Entity& entity) -> UIShown& {
				// try_emplace は、まだ無いときだけ既定の値で入れる（inserted が true）
				auto [it, inserted] = shown.try_emplace(entity.GetId());
				if (inserted) {
					const UIStatesComponent* states = entity.Get<UIStatesComponent>();
					it->second = (states && states->runtime.started) ? states->runtime.shown : UIShown::FromAuthored(entity);
				}
				return it->second;
			};

			// --- 流し始めた順に重ねる（足す・掛けるは重なり、その値にする物は後の物が勝つ） ---
			struct Item {
				uint64_t sequence;
				const UIMotionPlaying* playing;
			};
			std::vector<Item> items;
			world.ForEach<UIRectComponent>([&](Entity&, UIRectComponent& rect) {
				for (const UIMotionPlaying& p : rect.runtime.motions) { items.push_back({ p.sequence, &p }); }
			});
			std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.sequence < b.sequence; });
			for (const Item& item : items) {
				const UIMotionPlaying& p = *item.playing;
				if (!p.asset) { continue; }
				for (size_t i = 0; i < p.asset->tracks.size() && i < p.targets.size(); ++i) {
					const UIMotionAsset::Track& track = p.asset->tracks[i];
					Entity* target = p.targets[i] == kInvalidEntity ? nullptr : world.Find(p.targets[i]);
					if (!target || track.keys.empty()) { continue; }
					UIMotionAsset::ApplyTo(at(*target), track.channel, track.mode, UIMotionAsset::Evaluate(track, p.time));
				}
			}
			// --- エディタのタイムライン（止めた時刻の見た目。いちばん上に） ---
			if (preview.active && preview.asset) {
				if (Entity* root = world.Find(preview.root)) {
					for (const UIMotionAsset::Track& track : preview.asset->tracks) {
						Entity* target = FindTarget(world, *root, track.target);
						if (!target || track.keys.empty()) { continue; }
						UIMotionAsset::ApplyTo(at(*target), track.channel, track.mode, UIMotionAsset::Evaluate(track, preview.seconds));
					}
				}
			}

			// --- UIRect の runtime.shown へ渡す ---
			world.ForEach<UIRectComponent>([&](Entity& entity, UIRectComponent& rect) {
				if (auto it = shown.find(entity.GetId()); it != shown.end()) {
					rect.runtime.hasShown = true;
					rect.runtime.shown = it->second;
					return;
				}
				const UIStatesComponent* states = entity.Get<UIStatesComponent>();
				rect.runtime.hasShown = states && states->runtime.started;
				if (rect.runtime.hasShown) { rect.runtime.shown = states->runtime.shown; }
			});
		}
	}
}
