#include "GameAudio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>

#include "externals/nlohmann/json.hpp"

#include "ECS/EditorView.h"
#include "ECS/GameClock.h"
#include "ECS/SceneFlow.h"
#include "ECS/SceneSerializer.h"
#include "Audio/Audio.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#include "Debug/EditorPanels.h"
#include "Framework/LaunchOptions.h"
#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using nlohmann::ordered_json;
using MyMath::Vector3;
namespace fs = std::filesystem;

namespace EwanEngine::GameAudio {

	namespace {

		//=============================================================================
		// 定数・ファイルの名前
		//=============================================================================


		constexpr const char* kFolder = "resources/sounds";
		constexpr const char* kSettingsExtension = ".sound.json";
		/// <summary>同時に鳴らす数の上限（全部の音で）。超えたら古い効果音から止める</summary>
		constexpr size_t kMaxVoices = 64;
		/// <summary>ファイルの書き換えを見る間隔（更新の回数。0.5 秒）</summary>
		constexpr int kPollInterval = 30;
		constexpr const char* kMaster = "master";

		// ===== UTF-8 の文字列をパスに =====
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== パスを UTF-8 の文字列に =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		// ===== 音のファイルか（拡張子で見る） =====
		bool IsSoundFile(const fs::path& path) {
			std::string ext = path.extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return ext == ".wav" || ext == ".mp3" || ext == ".m4a";
		}

		//=============================================================================
		// 音の設定・鳴っている音・持ち物
		//=============================================================================


		/// <summary>音1つの設定（名前.sound.json）。無ければこの既定</summary>
		struct SoundSettings {
			float volumeMin = 1.0f;
			float volumeMax = 1.0f;
			float pitchMin = 1.0f;
			float pitchMax = 1.0f;
			std::string group = "se";
			/// <summary>この音を同時に鳴らす数。超えたら古い方を止める</summary>
			int maxVoices = 8;
			bool loop = false;
			/// <summary>場所を渡されたら、距離と左右を付ける</summary>
			bool spatial = true;
			/// <summary>ここまでは同じ音量（m）</summary>
			float minDistance = 2.0f;
			/// <summary>ここで聞こえなくなる（m）</summary>
			float maxDistance = 40.0f;
			/// <summary>true ならゲームの時間に従う（スローで低く遅く、ヒットストップで止まる）。既定は従わない</summary>
			bool followGameTime = false;
		};

		struct SoundAsset {
			std::string name;
			std::string path;
			std::string settingsPath;
			SoundSettings settings;
			Audio::SoundData data;
			float durationSeconds = 0.0f;
			fs::file_time_type soundTime{};
			fs::file_time_type settingsTime{};
		};

		struct Voice {
			Handle id = 0;
			std::shared_ptr<const SoundAsset> asset;
			/// <summary>XAudio2 の音の番号。音を出せない環境では 0 のまま、長さだけ数える</summary>
			Audio::VoiceHandle audio = 0;
			bool spatial = false;
			Vector3 position = { 0.0f, 0.0f, 0.0f };
			float volume = 1.0f;
			float pitch = 1.0f;
			bool loop = false;
			float remainingSeconds = 0.0f;
			/// <summary>BGM のつなぎ。fade が fadeTarget へ毎秒 fadeRate で動く。0 まで下がったら止める</summary>
			float fade = 1.0f;
			float fadeTarget = 1.0f;
			float fadeRate = 0.0f;
			bool preview = false;
			bool paused = false;
			/// <summary>今の音量と左右（窓口で読める）</summary>
			float gain = 1.0f;
			float pan = 0.0f;
			float appliedPitch = 1.0f;
		};

		// --- 持ち物。シーンをまたぐのでここに ---
		std::map<std::string, std::shared_ptr<SoundAsset>> g_sounds;
		std::set<std::string> g_reported;
		std::vector<Voice> g_voices;
		Handle g_nextId = 1;
		Handle g_music = 0;
		Handle g_preview = 0;
		std::map<std::string, float> g_groups;
		bool g_commandsRegistered = false;
		int g_pollCounter = 0;
		std::mt19937 g_random{ 12345u };
		// 今の更新のゲームの状態。Audio システムが更新のたびに渡し、使ったら「止めない」へ戻す
		bool g_simulating = true;
		float g_timeScale = 1.0f;
		float g_frameDelta = 1.0f;

		//=============================================================================
		// 音を読む
		//=============================================================================


		// ===== 同じ問題は1回だけ報告する =====
		void ReportOnce(const std::string& key, const std::string& message) {
			// insert の second は「新しく入ったか」（前に入っていたら false で、報告しない）
			if (g_reported.insert(key).second) { ReportProblem("[Audio] " + message + "\n"); }
		}

		// ===== 数か範囲を読む =====
		/// <summary>{"random": [a, b]} か数</summary>
		void ReadRange(const json& j, const char* key, float& lo, float& hi, const std::string& where) {
			if (!j.contains(key)) { return; }
			const json& v = j[key];
			if (v.is_number()) {
				lo = hi = v.get<float>();
			} else if (v.is_object() && v.contains("random") && v["random"].is_array() && v["random"].size() == 2 && v["random"][0].is_number() && v["random"][1].is_number()) {
				lo = v["random"][0].get<float>();
				hi = v["random"][1].get<float>();
			} else {
				ReportProblem("[Audio] " + where + ": " + key + " must be a number or {\"random\": [a, b]}\n");
			}
		}

		// ===== 音の設定（名前.sound.json）を読む =====
		SoundSettings ReadSettings(const std::string& path) {
			// --- ファイルを読む ---
			SoundSettings s;
			std::ifstream file(ToPath(path), std::ios::binary);
			if (!file) { return s; } // 無ければ既定
			const json j = json::parse(file, nullptr, false, true);
			if (j.is_discarded() || !j.is_object()) {
				ReportProblem("[Audio] broken JSON: " + path + "\n");
				return s;
			}
			// --- 知らないキーを知らせる ---
			// キーの打ち間違いは黙って既定値になるので知らせる
			static const std::set<std::string> kKnown = { "volume", "pitch", "group", "maxVoices", "loop", "spatial", "minDistance", "maxDistance", "time", "description" };
			for (const auto& [key, value] : j.items()) {
				if (!key.starts_with("_") && !kKnown.contains(key)) { ReportProblem("[Audio] " + path + ": unknown key \"" + key + "\"\n"); }
			}

			// --- 値を読む ---
			ReadRange(j, "volume", s.volumeMin, s.volumeMax, path);
			ReadRange(j, "pitch", s.pitchMin, s.pitchMax, path);
			s.group = j.value("group", s.group);
			s.maxVoices = (std::max)(1, j.value("maxVoices", s.maxVoices));
			s.loop = j.value("loop", s.loop);
			s.spatial = j.value("spatial", s.spatial);
			s.minDistance = (std::max)(0.0f, j.value("minDistance", s.minDistance));
			s.maxDistance = (std::max)(s.minDistance + 0.01f, j.value("maxDistance", s.maxDistance));
			const std::string time = j.value("time", std::string("realtime"));
			if (time != "realtime" && time != "game") { ReportProblem("[Audio] " + path + ": time must be \"realtime\" or \"game\"\n"); }
			s.followGameTime = time == "game";
			return s;
		}

		// ===== 名前から音のファイルを探す =====
		/// <summary>名前 → ファイル。同じ名前が2つあれば空（理由は報告）</summary>
		std::string FindSoundFile(const std::string& name) {
			std::error_code ec;
			std::string found;
			int count = 0;
			for (const auto& file : fs::recursive_directory_iterator(ToPath(kFolder), fs::directory_options::skip_permission_denied, ec)) {
				if (file.is_regular_file() && IsSoundFile(file.path()) && ToUtf8(file.path().stem()) == name) {
					found = ToUtf8(file.path());
					++count;
				}
			}
			if (count > 1) {
				ReportOnce("twice:" + name, "sound name used twice: " + name + " (rename one of the files under " + kFolder + ")");
				return {};
			}
			return found;
		}

		// ===== 音のファイルと設定を読む =====
		std::shared_ptr<SoundAsset> Load(const std::string& name, const std::string& path) {
			auto asset = std::make_shared<SoundAsset>();
			asset->name = name;
			asset->path = path;
			const fs::path soundPath = ToPath(path);
			asset->settingsPath = ToUtf8(soundPath.parent_path() / ToPath(name + kSettingsExtension));
			asset->settings = ReadSettings(asset->settingsPath);
			std::error_code ec;
			const std::string absolute = ToUtf8(fs::absolute(soundPath, ec));
			asset->data = Audio::GetInstance()->SoundLoadWave(absolute.c_str());
			if (asset->data.pBuffer == nullptr) {
				ReportOnce("decode:" + name, "cannot read sound: " + path);
				return nullptr;
			}
			const uint32_t bytesPerSecond = asset->data.wfex.Format.nAvgBytesPerSec;
			asset->durationSeconds = bytesPerSecond > 0 ? static_cast<float>(asset->data.bufferSize) / static_cast<float>(bytesPerSecond) : 0.0f;
			asset->soundTime = fs::last_write_time(soundPath, ec);
			asset->settingsTime = fs::last_write_time(ToPath(asset->settingsPath), ec);
			return asset;
		}

		// ===== 名前で音を引く（初めてなら読む） =====
		std::shared_ptr<SoundAsset> Get(const std::string& name) {
			if (auto it = g_sounds.find(name); it != g_sounds.end()) { return it->second; }
			const std::string path = FindSoundFile(name);
			if (path.empty()) {
				ReportOnce("missing:" + name, "sound not found: " + name + " (no " + name + ".wav / .mp3 / .m4a under " + kFolder + ")");
				return nullptr;
			}
			auto asset = Load(name, path);
			g_sounds[name] = asset; // 読めなくても覚える（ファイルが直されたら Poll が読み直す）
			return asset;
		}

		// ===== 書き換えを見て読み直す =====
		/// <summary>読んだ音のファイルと設定の書き換えを見る。鳴っている音は前のデータのまま鳴り終わる（shared_ptr が持っている）</summary>
		void Poll() {
			for (auto& [name, asset] : g_sounds) {
				if (!asset) { continue; }
				std::error_code ec;
				const fs::file_time_type soundTime = fs::last_write_time(ToPath(asset->path), ec);
				const bool soundChanged = !ec && soundTime != asset->soundTime;
				std::error_code ec2;
				const fs::file_time_type settingsTime = fs::last_write_time(ToPath(asset->settingsPath), ec2);
				const bool settingsChanged = ec2 ? asset->settingsTime != fs::file_time_type{} : settingsTime != asset->settingsTime;
				if (!soundChanged && !settingsChanged) { continue; }
				if (auto reloaded = Load(name, asset->path)) {
					asset = std::move(reloaded);
					Log("[Audio] reloaded " + asset->path + "\n");
				}
			}
		}

		//=============================================================================
		// 鳴っている音の扱い
		//=============================================================================


		// ===== 範囲の中の値を1つ選ぶ =====
		float RandomBetween(float lo, float hi) {
			if (lo == hi) { return lo; }
			return lo + (hi - lo) * std::uniform_real_distribution<float>(0.0f, 1.0f)(g_random);
		}

		// ===== 番号で鳴っている音を探す =====
		Voice* FindVoice(Handle id) {
			if (id == 0) { return nullptr; }
			for (Voice& v : g_voices) { if (v.id == id) { return &v; } }
			return nullptr;
		}

		// ===== 鳴っている音を止めて外す =====
		void RemoveVoiceAt(size_t index) {
			Audio::GetInstance()->StopVoice(g_voices[index].audio);
			if (g_voices[index].id == g_music) { g_music = 0; }
			if (g_voices[index].id == g_preview) { g_preview = 0; }
			g_voices.erase(g_voices.begin() + static_cast<std::ptrdiff_t>(index));
		}

		// ===== 音量・左右・高さを決めて渡す =====
		/// <summary>距離と左右と高さを音へ渡す</summary>
		void Apply(Voice& v, bool hasListener, const Vector3& listener, const Vector3& right) {
			float gain = v.volume * v.fade;
			float pan = 0.0f;
			if (v.spatial && hasListener) {
				const SoundSettings& s = v.asset->settings;
				const Vector3 toSound = v.position - listener;
				const float distance = MyMath::Length(toSound);
				// 近いうちは同じ音量、遠くへ行くほどなめらかに小さく
				const float t = (std::clamp)((s.maxDistance - distance) / (s.maxDistance - s.minDistance), 0.0f, 1.0f);
				gain *= t * t;
				if (distance > 1e-4f) {
					// すぐ近くの音が左右に飛ばないように、近いほど真ん中へ寄せる
					const float nearScale = (std::min)(distance / (std::max)(s.minDistance, 0.01f), 1.0f);
					pan = MyMath::Dot(toSound / distance, right) * nearScale * 0.85f;
				}
			}
			const float pitch = v.pitch * (v.asset->settings.followGameTime && !v.preview ? g_timeScale : 1.0f);
			v.gain = gain;
			v.pan = pan;
			v.appliedPitch = pitch;
			Audio* audio = Audio::GetInstance();
			audio->SetVoiceVolume(v.audio, gain);
			audio->SetVoicePitch(v.audio, pitch);
			if (v.spatial) { audio->SetVoicePan(v.audio, pan); }
		}

		// ===== 聞く場所（カメラ）を取る =====
		bool GetListener(Vector3& position, Vector3& right) {
			if (!EditorView::HasLastMatrices()) { return false; }
			// ビュー行列の逆はカメラのワールド行列。1 行目が右向き、4 行目が場所
			const MyMath::Matrix4x4 world = MyMath::Inverse(EditorView::GetLastView());
			right = { world.m[0][0], world.m[0][1], world.m[0][2] };
			position = { world.m[3][0], world.m[3][1], world.m[3][2] };
			return true;
		}

		// ===== 音を鳴らし始める =====
		Handle StartVoice(const std::shared_ptr<SoundAsset>& asset, const PlayOptions& options, bool preview, const std::string& group) {
			const SoundSettings& s = asset->settings;

			// --- 上限を超えたら古い音を止める ---
			// この音の数と全体の数の上限。古い方を止める（BGM は止めない）
			int sameSound = 0;
			for (const Voice& v : g_voices) { sameSound += v.asset->name == asset->name ? 1 : 0; }
			if (sameSound >= s.maxVoices) {
				for (size_t i = 0; i < g_voices.size(); ++i) {
					if (g_voices[i].asset->name == asset->name && g_voices[i].id != g_music) { RemoveVoiceAt(i); break; }
				}
			}
			if (g_voices.size() >= kMaxVoices) {
				for (size_t i = 0; i < g_voices.size(); ++i) {
					if (g_voices[i].id != g_music && !g_voices[i].loop) { RemoveVoiceAt(i); break; }
				}
			}

			// --- 鳴っている音を作る ---
			Voice v;
			v.id = g_nextId++;
			v.asset = asset;
			v.volume = RandomBetween(s.volumeMin, s.volumeMax) * options.volume;
			v.pitch = RandomBetween(s.pitchMin, s.pitchMax) * options.pitch;
			v.loop = s.loop || options.forceLoop;
			v.spatial = options.hasPosition && s.spatial && !preview;
			v.position = options.position;
			v.remainingSeconds = asset->durationSeconds;
			v.preview = preview;

			// --- XAudio2 で鳴らす ---
			Audio::PlayDesc desc;
			desc.volume = 0.0f; // 下の Apply で決める（一瞬大きく鳴らないように）
			desc.loop = v.loop;
			desc.group = group;
			if (const auto it = g_groups.find(group); it == g_groups.end()) { g_groups[group] = 1.0f; }
			v.audio = Audio::GetInstance()->Play(asset->data, desc);

			Vector3 listener{};
			Vector3 right{};
			const bool hasListener = GetListener(listener, right);
			Apply(v, hasListener, listener, right);
			g_voices.push_back(std::move(v));
			return g_voices.back().id;
		}

		//=============================================================================
		// 音量のグループ・状態の JSON
		//=============================================================================


		// ===== game.json からグループの音量を読む =====
		/// <summary>game.json の "audio": {"groups": {"bgm": 0.8}}</summary>
		void ReadGroupVolumes() {
			g_groups = { { kMaster, 1.0f }, { "bgm", 1.0f }, { "se", 1.0f }, { "ui", 1.0f } };
			std::ifstream file(ToPath(SceneFlow::kGameConfigPath), std::ios::binary);
			if (!file) { return; }
			const json config = json::parse(file, nullptr, false, true);
			if (config.is_discarded() || !config.is_object() || !config.contains("audio")) { return; }
			const json& audio = config["audio"];
			if (!audio.is_object()) { ReportProblem(std::string("[Audio] ") + SceneFlow::kGameConfigPath + ": audio must be an object\n"); return; }
			for (const auto& [key, value] : audio.items()) {
				if (key != "groups") { ReportProblem(std::string("[Audio] ") + SceneFlow::kGameConfigPath + ": audio: unknown key \"" + key + "\"\n"); }
			}
			if (!audio.contains("groups") || !audio["groups"].is_object()) { return; }
			for (const auto& [group, volume] : audio["groups"].items()) {
				if (volume.is_number()) { g_groups[group] = volume.get<float>(); }
				else { ReportProblem(std::string("[Audio] ") + SceneFlow::kGameConfigPath + ": audio.groups." + group + " must be a number\n"); }
			}
		}

		// ===== グループの音量を XAudio2 へ渡す =====
		void ApplyGroupVolume(const std::string& group, float volume) {
			Audio* audio = Audio::GetInstance();
			const LaunchOptions& launch = GetLaunchOptions();
			// テストの最中は音を出さない（数と長さは同じように進む）
			const bool muted = launch.smoke || !launch.test.empty();
			if (group == kMaster) { audio->SetMasterVolume(muted ? 0.0f : volume); }
			else { audio->SetGroupVolume(group, volume); }
		}

		// ===== 鳴っている音を JSON に（窓口） =====
		json VoiceToJson(const Voice& v) {
			return json{
				{ "id", v.id }, { "sound", v.asset->name }, { "group", v.asset->settings.group }, { "gain", v.gain }, { "pan", v.pan },
				{ "pitch", v.appliedPitch }, { "loop", v.loop }, { "music", v.id == g_music }, { "paused", v.paused }, { "spatial", v.spatial },
			};
		}

		//=============================================================================
		// エディタの Audio パネル（ImGui）
		//=============================================================================


#ifdef USE_IMGUI
		std::string g_panelSelected;
		SoundSettings g_panelDraft;
		bool g_panelDirty = false;
		std::array<char, 64> g_panelGroup = {};

		// ===== パネルで直す音を選ぶ =====
		void SelectForPanel(const std::string& name) {
			g_panelSelected = name;
			g_panelDirty = false;
			if (auto asset = Get(name)) {
				g_panelDraft = asset->settings;
				strncpy_s(g_panelGroup.data(), g_panelGroup.size(), g_panelDraft.group.c_str(), _TRUNCATE);
			}
		}

		// ===== 音の設定をファイルに書く =====
		/// <summary>既定と違う所だけを書く（手で読みやすいように）</summary>
		void SaveSettings(const SoundAsset& asset, const SoundSettings& s) {
			const SoundSettings d;
			ordered_json j = ordered_json::object();
			auto range = [&](const char* key, float lo, float hi, float def) {
				if (lo != hi) { j[key] = ordered_json{ { "random", { lo, hi } } }; }
				else if (lo != def) { j[key] = lo; }
			};
			range("volume", s.volumeMin, s.volumeMax, 1.0f);
			range("pitch", s.pitchMin, s.pitchMax, 1.0f);
			if (s.group != d.group) { j["group"] = s.group; }
			if (s.maxVoices != d.maxVoices) { j["maxVoices"] = s.maxVoices; }
			if (s.loop != d.loop) { j["loop"] = s.loop; }
			if (s.spatial != d.spatial) { j["spatial"] = s.spatial; }
			if (s.minDistance != d.minDistance) { j["minDistance"] = s.minDistance; }
			if (s.maxDistance != d.maxDistance) { j["maxDistance"] = s.maxDistance; }
			if (s.followGameTime) { j["time"] = "game"; }
			std::error_code ec;
			if (j.empty()) {
				fs::remove(ToPath(asset.settingsPath), ec); // 全部既定ならファイルは要らない
			} else {
				std::ofstream file(ToPath(asset.settingsPath));
				file << SceneSerializer::ToText(j);
			}
			Poll();
		}

		// ===== グループの音量を game.json に書く =====
		void SaveGroupVolumes() {
			// --- 今の game.json を読む（ほかのキーを残すため） ---
			ordered_json config = ordered_json::object();
			{
				std::ifstream file(ToPath(SceneFlow::kGameConfigPath), std::ios::binary);
				if (file) {
					ordered_json read = ordered_json::parse(file, nullptr, false, true);
					if (read.is_object()) { config = std::move(read); }
				}
			}

			// --- 1 でないグループだけを書く ---
			ordered_json groups = ordered_json::object();
			for (const auto& [group, volume] : g_groups) {
				if (volume != 1.0f) { groups[group] = volume; }
			}
			if (groups.empty()) { config.erase("audio"); } else { config["audio"] = ordered_json{ { "groups", groups } }; }
			std::ofstream file(ToPath(SceneFlow::kGameConfigPath));
			file << SceneSerializer::ToText(config);
			Log(std::string("[Audio] saved the group volumes to ") + SceneFlow::kGameConfigPath + "\n");
		}

		// ===== Audio パネルを描く =====
		void DrawPanel() {
			bool contentVisible = false;
			if (!EditorPanels::Begin("Audio", 0, true, &contentVisible)) { return; }
			if (!contentVisible) { ImGui::End(); return; }

			if (!Audio::GetInstance()->HasDevice()) {
				ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "音を出す機器がありません（音なしで動いています）");
			}

			// --- 音量のグループ ---
			ImGui::SeparatorText("音量のグループ");
			for (auto& [group, volume] : g_groups) {
				float v = volume;
				ImGui::SetNextItemWidth(180.0f);
				if (ImGui::DragFloat(group.c_str(), &v, 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) { SetGroupVolume(group, v); }
			}
			if (ImGui::Button("音量を保存")) { SaveGroupVolumes(); }
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("game.json の audio.groups に書く（1 のグループは書かない）"); }

			// --- 鳴っている音 ---
			ImGui::SeparatorText("鳴っている音");
			const Voice* music = FindVoice(g_music);
			ImGui::Text("BGM: %s", music ? music->asset->name.c_str() : "（なし）");
			if (music) {
				ImGui::SameLine();
				if (ImGui::SmallButton("止める")) { StopMusic(); }
			}
			ImGui::Text("鳴っている数: %d", static_cast<int>(g_voices.size()));
			ImGui::SameLine();
			if (ImGui::SmallButton("全部止める")) { StopAll(); }

			// --- 音の一覧 ---
			ImGui::SeparatorText("音");
			const std::vector<std::string> sounds = ListSounds();
			if (ImGui::BeginChild("##sounds", ImVec2(0.0f, 140.0f), ImGuiChildFlags_Borders)) {
				for (const std::string& name : sounds) {
					ImGui::PushID(name.c_str());
					if (ImGui::SmallButton("鳴らす")) { Preview(name); }
					ImGui::SameLine();
					if (ImGui::Selectable(name.c_str(), g_panelSelected == name)) { SelectForPanel(name); }
					ImGui::PopID();
				}
				if (sounds.empty()) { ImGui::TextDisabled("resources/sounds/ に .wav / .mp3 / .m4a を置くと出ます"); }
			}
			ImGui::EndChild();

			// --- 選んだ音の設定 ---
			auto it = g_panelSelected.empty() ? g_sounds.end() : g_sounds.find(g_panelSelected);
			if (it != g_sounds.end() && it->second) {
				SoundSettings& s = g_panelDraft;
				bool changed = false;
				ImGui::SeparatorText(g_panelSelected.c_str());
				ImGui::Text("%.2f 秒", it->second->durationSeconds);
				ImGui::SetNextItemWidth(180.0f);
				changed |= ImGui::DragFloatRange2("音量", &s.volumeMin, &s.volumeMax, 0.01f, 0.0f, 4.0f, "%.2f", "%.2f");
				ImGui::SetItemTooltip("この間で毎回変わる（同じ音の繰り返しが耳につかない）");
				ImGui::SetNextItemWidth(180.0f);
				changed |= ImGui::DragFloatRange2("高さ", &s.pitchMin, &s.pitchMax, 0.01f, 0.125f, 8.0f, "%.2f", "%.2f");
				ImGui::SetItemTooltip("2 で 1 オクターブ上で倍速。この間で毎回変わる");
				ImGui::SetNextItemWidth(180.0f);
				if (ImGui::InputText("グループ", g_panelGroup.data(), g_panelGroup.size())) { s.group = g_panelGroup.data(); changed = true; }
				ImGui::SetNextItemWidth(180.0f);
				changed |= ImGui::DragInt("同時に鳴らす数", &s.maxVoices, 0.1f, 1, 64);
				changed |= ImGui::Checkbox("繰り返す", &s.loop);
				changed |= ImGui::Checkbox("場所のある音", &s.spatial);
				ImGui::SetItemTooltip("場所を渡されたら、距離で小さくなり左右に振れる");
				if (s.spatial) {
					ImGui::SetNextItemWidth(180.0f);
					changed |= ImGui::DragFloat("同じ音量の距離（m）", &s.minDistance, 0.1f, 0.0f, 1000.0f, "%.1f");
					ImGui::SetNextItemWidth(180.0f);
					changed |= ImGui::DragFloat("聞こえなくなる距離（m）", &s.maxDistance, 0.5f, 0.1f, 5000.0f, "%.1f");
				}
				changed |= ImGui::Checkbox("ゲームの時間に従う", &s.followGameTime);
				ImGui::SetItemTooltip("スローで低く遅くなり、ヒットストップで止まる。切っていれば、いつも普通に鳴る");
				g_panelDirty |= changed;
				ImGui::BeginDisabled(!g_panelDirty);
				if (ImGui::Button("設定を保存")) {
					s.maxDistance = (std::max)(s.maxDistance, s.minDistance + 0.01f);
					SaveSettings(*it->second, s);
					g_panelDirty = false;
				}
				ImGui::EndDisabled();
				ImGui::SameLine();
				ImGui::TextDisabled("%s", g_panelDirty ? "（保存すると音に効く）" : "");
			}
			ImGui::End();
		}
#endif
	}

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	// ===== ゲームの始めに音量を読む =====
	void Initialize() {
		ReadGroupVolumes();
		for (const auto& [group, volume] : g_groups) { ApplyGroupVolume(group, volume); }
	}

	// ===== 全部止めて手放す =====
	void Shutdown() {
		StopAll();
		g_sounds.clear();
		g_reported.clear();
		g_groups.clear();
#ifdef USE_IMGUI
		g_panelSelected.clear();
#endif
	}

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== ゲームの状態を受け取る =====
	void SetWorldState(bool simulating, float timeScale, float frameDelta) {
		g_simulating = simulating;
		g_timeScale = timeScale;
		g_frameDelta = frameDelta;
	}

	// ===== 鳴っている音を進める =====
	void Update() {
		// --- ファイルの書き換えを見る ---
		if (++g_pollCounter >= kPollInterval) {
			g_pollCounter = 0;
			Poll();
		}

		// --- 音ごとに止める・つなぐ・終わりを見る ---
		Vector3 listener{};
		Vector3 right{};
		const bool hasListener = GetListener(listener, right);
		const float seconds = GameClock::kFrameSeconds;
		Audio* audio = Audio::GetInstance();

		for (size_t i = 0; i < g_voices.size();) {
			Voice& v = g_voices[i];

			// 止めている間（エディタの一時停止）は全部止まる。試聴だけは鳴る。
			// ゲームの時間に従う音は、ヒットストップでも止まる
			const bool hitStopped = v.asset->settings.followGameTime && g_frameDelta <= 0.0f;
			const bool paused = !v.preview && (!g_simulating || hitStopped);
			if (paused != v.paused) {
				v.paused = paused;
				audio->SetVoicePaused(v.audio, paused);
			}

			if (!paused) {
				if (v.fade != v.fadeTarget) {
					const float step = v.fadeRate * seconds;
					v.fade = v.fade < v.fadeTarget ? (std::min)(v.fade + step, v.fadeTarget) : (std::max)(v.fade - step, v.fadeTarget);
					if (v.fade <= 0.0f && v.fadeTarget <= 0.0f) { RemoveVoiceAt(i); continue; }
				}
				// 音を出せない環境でも、同じ長さで終わる
				const float pitch = v.pitch * (v.asset->settings.followGameTime ? g_timeScale : 1.0f);
				v.remainingSeconds -= seconds * pitch;
				const bool ended = !v.loop && (v.audio != 0 ? !audio->IsVoicePlaying(v.audio) : v.remainingSeconds <= 0.0f);
				if (ended) { RemoveVoiceAt(i); continue; }
			}
			Apply(v, hasListener, listener, right);
			++i;
		}

		// --- 受け取った状態を戻す ---
		// 次の更新で Audio システムが渡さなければ「止めない」（Audio システムの無いシーン）
		g_simulating = true;
		g_timeScale = 1.0f;
		g_frameDelta = 1.0f;
	}

	//=============================================================================
	// 鳴らす・止める
	//=============================================================================


	// ===== 名前で鳴らす =====
	Handle Play(const std::string& name, const PlayOptions& options) {
		auto asset = Get(name);
		if (!asset) { return 0; }
		return StartVoice(asset, options, false, asset->settings.group);
	}

	// ===== 止める =====
	void Stop(Handle handle) {
		for (size_t i = 0; i < g_voices.size(); ++i) {
			if (g_voices[i].id == handle) { RemoveVoiceAt(i); return; }
		}
	}

	// ===== 繰り返している音だけ止める =====
	void StopIfLooping(Handle handle) {
		if (const Voice* v = FindVoice(handle); v && v->loop) { Stop(handle); }
	}

	// ===== 場所を動かす =====
	void SetPosition(Handle handle, const Vector3& position) {
		if (Voice* v = FindVoice(handle)) { v->position = position; }
	}

	// ===== 鳴っているか =====
	bool IsPlaying(Handle handle) { return FindVoice(handle) != nullptr; }

	//=============================================================================
	// BGM
	//=============================================================================


	// ===== BGM を切り替える =====
	bool PlayMusic(const std::string& name, float fadeSeconds, float volume) {
		auto asset = Get(name);
		if (!asset) { return false; }
		fadeSeconds = (std::max)(fadeSeconds, 0.0f);
		// 同じ曲なら続ける（シーンが替わっても途切れない）
		if (Voice* current = FindVoice(g_music)) {
			if (current->asset->name == name && current->fadeTarget > 0.0f) { return true; }
		}
		StopMusic(fadeSeconds);

		PlayOptions options;
		options.forceLoop = true;
		options.volume = volume;
		// BGM の既定のグループは "bgm"（設定で変えていなければ）
		const std::string group = asset->settings.group == SoundSettings{}.group ? "bgm" : asset->settings.group;
		const Handle id = StartVoice(asset, options, false, group);
		g_music = id;
		if (fadeSeconds > 0.0f) {
			Voice* v = FindVoice(id);
			v->fade = 0.0f;
			v->fadeTarget = 1.0f;
			v->fadeRate = 1.0f / fadeSeconds;
		}
		return true;
	}

	// ===== BGM を小さくして止める =====
	void StopMusic(float fadeSeconds) {
		Voice* v = FindVoice(g_music);
		if (!v) { return; }
		const Handle id = g_music;
		g_music = 0;
		if (fadeSeconds <= 0.0f) { Stop(id); return; }
		v->fadeTarget = 0.0f;
		v->fadeRate = 1.0f / fadeSeconds;
	}

	//=============================================================================
	// 音量のグループ
	//=============================================================================


	// ===== グループの音量を変える =====
	void SetGroupVolume(const std::string& group, float volume) {
		volume = (std::clamp)(volume, 0.0f, 4.0f);
		g_groups[group] = volume;
		ApplyGroupVolume(group, volume);
	}

	// ===== グループの音量を読む =====
	float GetGroupVolume(const std::string& group) {
		const auto it = g_groups.find(group);
		return it == g_groups.end() ? 1.0f : it->second;
	}

	//=============================================================================
	// 全部止める・試聴・一覧
	//=============================================================================


	// ===== 全部止める（BGM も） =====
	void StopAll() {
		Audio* audio = Audio::GetInstance();
		for (const Voice& v : g_voices) { audio->StopVoice(v.audio); }
		g_voices.clear();
		g_music = 0;
		g_preview = 0;
	}

	// ===== 試しに鳴らす =====
	void Preview(const std::string& name) {
		auto asset = Get(name);
		if (!asset) { return; }
		Stop(g_preview);
		g_preview = StartVoice(asset, PlayOptions{}, true, asset->settings.group);
#ifdef USE_IMGUI
		SelectForPanel(name);
#endif
	}

	// ===== 音の名前の一覧 =====
	std::vector<std::string> ListSounds() {
		std::set<std::string> names;
		std::error_code ec;
		for (const auto& file : fs::recursive_directory_iterator(ToPath(kFolder), fs::directory_options::skip_permission_denied, ec)) {
			if (file.is_regular_file() && IsSoundFile(file.path())) { names.insert(ToUtf8(file.path().stem())); }
		}
		return { names.begin(), names.end() };
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== audio.* を載せる =====
	void RegisterRemoteCommands() {
		if (g_commandsRegistered) { return; }
		g_commandsRegistered = true;
		using Result = std::optional<json>;
		RemoteConsole::Register("audio.list", "sounds under resources/sounds", [](const json&, uint64_t) -> Result {
			return json{ { "sounds", ListSounds() } };
		});
		RemoteConsole::Register("audio.play", "play a sound. args: {sound, position?: [x,y,z], volume?, pitch?}", [](const json& args, uint64_t) -> Result {
			PlayOptions options;
			if (args.contains("position")) {
				const auto p = args["position"].get<std::vector<float>>();
				if (p.size() != 3) { throw std::runtime_error("position must be [x, y, z]"); }
				options.hasPosition = true;
				options.position = { p[0], p[1], p[2] };
			}
			options.volume = args.value("volume", 1.0f);
			options.pitch = args.value("pitch", 1.0f);
			const std::string sound = args.at("sound").get<std::string>();
			const Handle id = Play(sound, options);
			if (id == 0) { throw std::runtime_error("sound not found: " + sound); }
			return json{ { "id", id } };
		});
		RemoteConsole::Register("audio.stop", "stop one sound or all of them. args: {id} or {} (all, with the music)", [](const json& args, uint64_t) -> Result {
			if (args.contains("id")) { Stop(args["id"].get<Handle>()); } else { StopAll(); }
			return json::object();
		});
		RemoteConsole::Register("audio.music", "switch the music. args: {sound, fadeSeconds?} or {fadeSeconds?} (stop)", [](const json& args, uint64_t) -> Result {
			const float fade = args.value("fadeSeconds", 1.0f);
			if (args.contains("sound")) {
				const std::string sound = args["sound"].get<std::string>();
				if (!PlayMusic(sound, fade)) { throw std::runtime_error("sound not found: " + sound); }
			} else {
				StopMusic(fade);
			}
			return json::object();
		});
		RemoteConsole::Register("audio.group", "read or change a group's volume (\"master\" is everything). args: {name, volume?}", [](const json& args, uint64_t) -> Result {
			const std::string name = args.at("name").get<std::string>();
			if (args.contains("volume")) { SetGroupVolume(name, args["volume"].get<float>()); }
			return json{ { "name", name }, { "volume", GetGroupVolume(name) } };
		});
		RemoteConsole::Register("audio.preview", "play a sound for trying it out (also while stopped). args: {sound}", [](const json& args, uint64_t) -> Result {
			Preview(args.at("sound").get<std::string>());
			return json::object();
		});
		RemoteConsole::Register("audio.state", "sounds playing now (gain, pan, pitch), the music and the groups", [](const json&, uint64_t) -> Result {
			json voices = json::array();
			for (const Voice& v : g_voices) { voices.push_back(VoiceToJson(v)); }
			const Voice* music = FindVoice(g_music);
			return json{
				{ "voices", voices }, { "count", g_voices.size() }, { "music", music ? music->asset->name : std::string() },
				{ "groups", g_groups }, { "device", Audio::GetInstance()->HasDevice() },
			};
		});
	}

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== Audio パネル =====
	void DrawImGui() {
#ifdef USE_IMGUI
		DrawPanel();
#endif
	}
}
