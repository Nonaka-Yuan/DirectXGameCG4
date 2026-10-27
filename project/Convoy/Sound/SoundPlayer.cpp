#include "SoundPlayer.h"

#include <algorithm>
#include <filesystem>
#include <Windows.h>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[SoundPlayer] " + message + "\n").c_str());
	}
}

SoundPlayer* SoundPlayer::GetInstance() {
	static SoundPlayer instance;
	return &instance;
}

void SoundPlayer::Initialize(const std::string& tablePath) {
	if (initialized_) {
		Finalize();
	}

	SoundTable::Load(table_, tablePath);

	// **SEだけ先に読みます。** 鳴らす瞬間に読み込むと、その場で引っかかるためです。
	//
	// BGMは後回しにします。**展開後のPCMがそのまま乗るので、4分の曲1本で40MB前後**あり、
	// 全部読むと起動が数秒延びます（実測で約5秒）。曲は画面が変わる瞬間にしか要らないので、
	// そのとき1本だけ読めば足ります
	for (const auto& [id, entry] : table_.entries) {
		if (!entry.isBgm) {
			EnsureLoaded(id, entry);
		} else {
			loaded_[id]; // 枠だけ作っておく（ready = false）
		}
	}

	initialized_ = true;
}

bool SoundPlayer::EnsureLoaded(const std::string& id, const SoundEntry& entry) {
	Loaded& loaded = loaded_[id];
	if (loaded.ready || loaded.triedLoad) {
		return loaded.ready; // 一度失敗したパスを毎回試さない
	}
	loaded.triedLoad = true;

	// 無いパスは先に弾いて、警告を出す（読めないファイルは SoundLoadWave が空のデータを返す）。
	// **音源が揃う前に id だけ書いておけるように**、ここで弾きます
	std::error_code error;
	if (entry.path.empty() || !std::filesystem::exists(entry.path, error)) {
		Warn("missing file for \"" + id + "\": " + entry.path);
		return false;
	}

	loaded.data = Audio::GetInstance()->SoundLoadWave(entry.path.c_str());
	loaded.ready = (loaded.data.pBuffer != nullptr && loaded.data.bufferSize > 0);
	return loaded.ready;
}

void SoundPlayer::Finalize() {
	bgmVoice_ = 0;
	bgmId_.clear();
	pendingBgmId_.clear();

	Audio* audio = Audio::GetInstance();

	// **鳴っているものを先に全部止めます。** 単発のSEは番号を配っていないので、
	// こちらからは止められません。鳴ったままデータを解放すると、
	// XAudio2のスレッドが解放済みのメモリを読みに行って落ちます
	audio->StopAllVoices();
	for (auto& [id, loaded] : loaded_) {
		if (loaded.ready) {
			audio->SoundUnload(&loaded.data);
		}
	}
	loaded_.clear();
	initialized_ = false;
}

void SoundPlayer::Preload(const std::string& id) {
	const SoundEntry* entry = FindEntry(id);
	if (entry != nullptr) {
		EnsureLoaded(id, *entry);
	}
}

const SoundEntry* SoundPlayer::FindEntry(const std::string& id) const {
	auto found = table_.entries.find(id);
	return (found != table_.entries.end()) ? &found->second : nullptr;
}

bool SoundPlayer::CanPlay(const std::string& id, const SoundEntry& entry) {
	auto found = loaded_.find(id);
	if (found == loaded_.end() || !found->second.ready) {
		return false;
	}

	Loaded& loaded = found->second;
	if (loaded.cooldown > 0) {
		return false;
	}
	if (entry.maxPerFrame > 0 && loaded.playedThisFrame >= entry.maxPerFrame) {
		return false;
	}

	++loaded.playedThisFrame;
	loaded.cooldown = entry.cooldownFrames;
	return true;
}

void SoundPlayer::Play(const std::string& id, float volumeScale) {
	if (id.empty()) {
		return;
	}

	const SoundEntry* entry = FindEntry(id);
	if (entry == nullptr) {
		// **落としません。** id の書き間違いは ImGui に出して気づけるようにします
		++missCount_;
		lastMissId_ = id;
		return;
	}
	if (!CanPlay(id, *entry)) {
		return;
	}

	const float category = entry->isBgm ? table_.bgmVolume : table_.seVolume;
	Audio::GetInstance()->SoundPlayWave(
		loaded_[id].data, entry->volume * category * volumeScale, false);
	++playCount_;
	++loaded_[id].playsTotal;
}

void SoundPlayer::PlayAt(const std::string& id, const Vector3& position, float volumeScale) {
	if (id.empty()) {
		// **音を指定していない技は普通にあります。** 書き間違いとして数えないこと
		return;
	}

	const SoundEntry* entry = FindEntry(id);
	if (entry == nullptr) {
		++missCount_;
		lastMissId_ = id;
		return;
	}

	const float distanceScale = DistanceScale(*entry, position);
	if (distanceScale <= 0.0f) {
		return; // 遠すぎる。**鳴らさないことで、画面外の音で埋まるのを防ぐ**
	}

	Play(id, volumeScale * distanceScale);
}

float SoundPlayer::DistanceScale(const SoundEntry& entry, const Vector3& position) const {
	if (entry.maxDistance <= 0.0f) {
		return 1.0f; // 距離を無視する音（UIなど）
	}

	const float distance = Length(position - listener_);
	if (distance >= entry.maxDistance) {
		return 0.0f;
	}
	// 近いうちは落とさず、遠くなるほど急に小さくする
	const float rate = 1.0f - (distance / entry.maxDistance);
	return rate * rate;
}

Audio::VoiceHandle SoundPlayer::PlayLoop(const std::string& id, const Vector3& position) {
	if (id.empty()) {
		return 0;
	}

	const SoundEntry* entry = FindEntry(id);
	if (entry == nullptr) {
		++missCount_;
		lastMissId_ = id;
		return 0;
	}
	if (!EnsureLoaded(id, *entry)) {
		return 0;
	}

	// **1フレーム上限も間隔も見ません。** 続いている音は「始めて、止める」もので、
	// 連打で重なるものではないためです（重ねないのは始める側の責任）
	const float volume = entry->volume * table_.seVolume * DistanceScale(*entry, position);
	const Audio::VoiceHandle handle = Audio::GetInstance()->SoundPlayWave(loaded_[id].data, volume, true);
	if (handle != 0) {
		++playCount_;
		++loaded_[id].playsTotal;
	}
	return handle;
}

void SoundPlayer::StopLoop(Audio::VoiceHandle& handle) {
	if (handle == 0) {
		return;
	}
	Audio::GetInstance()->StopVoice(handle);
	handle = 0;
}

void SoundPlayer::UpdateLoop(Audio::VoiceHandle handle, const std::string& id, const Vector3& position) {
	if (handle == 0) {
		return;
	}
	const SoundEntry* entry = FindEntry(id);
	if (entry == nullptr) {
		return;
	}
	Audio::GetInstance()->SetVoiceVolume(
		handle, entry->volume * table_.seVolume * DistanceScale(*entry, position));
}

void SoundPlayer::PlayBgm(const std::string& id, int fadeFrames) {
	if (id == bgmId_ && bgmVoice_ != 0) {
		return; // 同じ曲。**画面が変わっても切らない**
	}

	if (id.empty()) {
		StopBgm(fadeFrames);
		return;
	}

	// 今なにも鳴っていなければ、フェードを待たずにすぐ始める
	if (bgmVoice_ == 0) {
		const SoundEntry* entry = FindEntry(id);
		if (entry == nullptr) {
			++missCount_;
			lastMissId_ = id;
			return;
		}

		// **曲はここで初めて読みます**（起動時に全部読むと数秒延びるため）。
		// 2回目からは読み済みなので、引っかかるのは最初の1回だけです
		if (!EnsureLoaded(id, *entry)) {
			return;
		}

		bgmId_ = id;
		bgmVoice_ = Audio::GetInstance()->SoundPlayWave(
			loaded_[id].data, entry->volume * table_.bgmVolume * bgmDuck_, entry->loop);
		bgmAppliedVolume_ = entry->volume * table_.bgmVolume * bgmDuck_;
		pendingBgmId_.clear();
		fadeRemain_ = 0;
		return;
	}

	// 鳴っているものを消してから差し替える。差し替えは Update が拾う
	pendingBgmId_ = id;
	pendingFadeFrames_ = fadeFrames;
	fadeLength_ = (std::max)(fadeFrames, 1);
	fadeRemain_ = fadeLength_;
}

void SoundPlayer::StopBgm(int fadeFrames) {
	if (bgmVoice_ == 0) {
		bgmId_.clear();
		pendingBgmId_.clear();
		return;
	}

	if (fadeFrames <= 0) {
		Audio::GetInstance()->StopVoice(bgmVoice_);
		bgmVoice_ = 0;
		bgmId_.clear();
		pendingBgmId_.clear();
		fadeRemain_ = 0;
		return;
	}

	pendingBgmId_.clear(); // 次の曲は無い＝消えたら終わり
	fadeLength_ = fadeFrames;
	fadeRemain_ = fadeFrames;
}

void SoundPlayer::SetBgmDuck(float scale) {
	bgmDuck_ = std::clamp(scale, 0.0f, 1.0f);
}

void SoundPlayer::Update() {
	// 1フレームあたりの上限と間隔を進める
	for (auto& [id, loaded] : loaded_) {
		loaded.playedThisFrame = 0;
		if (loaded.cooldown > 0) {
			--loaded.cooldown;
		}
	}

	if (bgmVoice_ == 0) {
		bgmAppliedVolume_ = 0.0f;
		return;
	}

	const SoundEntry* current = FindEntry(bgmId_);
	const float baseVolume = (current != nullptr)
		? current->volume * table_.bgmVolume * bgmDuck_
		: table_.bgmVolume * bgmDuck_;

	if (fadeRemain_ > 0) {
		--fadeRemain_;

		const float rate = static_cast<float>(fadeRemain_) / static_cast<float>((std::max)(fadeLength_, 1));
		bgmAppliedVolume_ = baseVolume * rate;
		Audio::GetInstance()->SetVoiceVolume(bgmVoice_, bgmAppliedVolume_);

		if (fadeRemain_ <= 0) {
			// 消え切った。止めてから、待たせていた曲があれば始める
			Audio::GetInstance()->StopVoice(bgmVoice_);
			bgmVoice_ = 0;
			bgmId_.clear();

			if (!pendingBgmId_.empty()) {
				const std::string next = pendingBgmId_;
				pendingBgmId_.clear();
				PlayBgm(next, pendingFadeFrames_);
			}
		}
		return;
	}

	// 平常時。**音量つまみとポーズの下げをここで追従させます**
	bgmAppliedVolume_ = baseVolume;
	Audio::GetInstance()->SetVoiceVolume(bgmVoice_, bgmAppliedVolume_);
}

void SoundPlayer::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	//
	// 今の曲だけは畳んだ状態でも見えるようにしておく。**鳴っているかどうかは、
	// 音が無い環境でも確かめたい**（音源が揃うまでは、これが唯一の手がかりです）
	ImGui::Text("BGM: %s  (%.2f)",
		bgmId_.empty() ? "(none)" : bgmId_.c_str(), bgmAppliedVolume_);

	// いちばん鳴っているSE。**「何かがずっと鳴っている」を畳んだままでも追える**ように
	{
		const std::string* topId = nullptr;
		int topCount = 0;
		for (const auto& [id, loaded] : loaded_) {
			if (loaded.playsTotal > topCount) {
				topCount = loaded.playsTotal;
				topId = &id;
			}
		}
		ImGui::Text("SE top: %s x%d", topId ? topId->c_str() : "(none)", topCount);
	}

	if (!ImGui::CollapsingHeader("Sound")) {
		return;
	}

	// 展開後のPCMがそのままメモリに乗ります。**mp3は圧縮が解けるので10倍以上に膨らみます**。
	// BGMを増やすときはここを見てください
	size_t totalBytes = 0;
	for (const auto& [id, loaded] : loaded_) {
		totalBytes += loaded.ready ? loaded.data.bufferSize : 0;
	}
	ImGui::Text("Entries: %d   played: %d   memory: %.1f MB",
		static_cast<int>(table_.entries.size()), playCount_,
		static_cast<double>(totalBytes) / (1024.0 * 1024.0));
	if (missCount_ > 0) {
		// id の書き間違いはここでしか気づけない。落とさない代わりに数えておく
		ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f),
			"unknown id x%d  (last: %s)", missCount_, lastMissId_.c_str());
	}

	ImGui::SeparatorText("Volume");
	ImGui::SliderFloat("SE", &table_.seVolume, 0.0f, 1.0f);
	ImGui::SliderFloat("BGM", &table_.bgmVolume, 0.0f, 1.0f);
	ImGui::Text("Now playing: %s  (%.2f)",
		bgmId_.empty() ? "(none)" : bgmId_.c_str(), bgmAppliedVolume_);
	if (ImGui::Button("Save Volumes")) {
		SoundTable::Save(table_, kDefaultTablePath);
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload Table")) {
		Initialize(kDefaultTablePath);
	}

	ImGui::SeparatorText("Test");
	ImGui::TextDisabled("Red = file missing. The id still works, it just stays silent");

	// 並び順が毎回変わると押しにくいので、id を並べ替えてから出す
	std::vector<const std::string*> ids;
	ids.reserve(table_.entries.size());
	for (const auto& [id, entry] : table_.entries) {
		ids.push_back(&id);
	}
	std::sort(ids.begin(), ids.end(),
		[](const std::string* a, const std::string* b) { return *a < *b; });

	for (const std::string* id : ids) {
		const SoundEntry& entry = table_.entries[*id];
		auto found = loaded_.find(*id);
		const bool ready = (found != loaded_.end() && found->second.ready);

		ImGui::PushID(id->c_str());
		if (ImGui::SmallButton(entry.isBgm ? "BGM" : "Play")) {
			if (entry.isBgm) {
				PlayBgm(*id);
			} else {
				Play(*id);
			}
		}
		ImGui::SameLine();
		if (ready) {
			ImGui::Text("%s", id->c_str());
		} else {
			ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", id->c_str());
		}
		ImGui::PopID();
	}

	if (ImGui::Button("Stop BGM")) {
		StopBgm();
	}
#endif
}
