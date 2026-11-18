#include "UIMotionEditor.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

#include "ECS/World.h"
#include "ECS/SceneSerializer.h"
#include "Base/Logger.h"

using nlohmann::json;
namespace fs = std::filesystem;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		/// <summary>これより近い時刻のキーは同じ時刻とみなす（秒）</summary>
		constexpr float kSameTime = 1e-4f;

		// ===== UTF-8 の文字列をパスに =====
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== 付け直しの番号を外した名前 =====
		/// <summary>"Title#2" → "Title"（プレハブの付け直しの名前。FindTarget は Title で探せる）</summary>
		std::string BaseName(const std::string& name) {
			const size_t hash = name.find('#');
			return hash == std::string::npos ? name : name.substr(0, hash);
		}

		// ===== 直せる写しを読む =====
		/// <summary>ファイルを読み直す（キャッシュではなく手元で直せる写し）。無ければ空の動き</summary>
		std::shared_ptr<UIMotionAsset> LoadEditable(const std::string& name) {
			std::ifstream file(ToPath(UIMotionLibrary::PathOf(name)), std::ios::binary);
			std::vector<std::string> problems;
			if (!file) {
				auto asset = std::make_shared<UIMotionAsset>();
				asset->name = name;
				asset->lengthSeconds = 0.5f;
				return asset;
			}
			const json j = json::parse(file, nullptr, false, true);
			auto asset = UIMotionAsset::Parse(j.is_discarded() ? json::object() : j, name, problems);
			for (const std::string& p : problems) { Log("[UI] motion " + name + ": " + p + "\n"); }
			return asset;
		}
	}

	//=============================================================================
	// 開く・閉じる・保存
	//=============================================================================


	// ===== 動きを開く =====
	void UIMotionEditor::Open(const std::string& name, EntityId root) {
		name_ = name;
		asset_ = LoadEditable(name);
		root_ = root;
		time_ = 0.0f;
		playing_ = false;
		dirty_ = !fs::exists(ToPath(UIMotionLibrary::PathOf(name)));
		undo_.clear();
		redo_.clear();
		ApplyPreview();
	}

	// ===== 閉じる =====
	void UIMotionEditor::Close() {
		asset_.reset();
		name_.clear();
		playing_ = false;
		recording_ = false;
		UIMotions::preview = {};
	}

	// ===== ファイルへ書く =====
	bool UIMotionEditor::Save(std::string* error) {
		if (!asset_) { return false; }
		const std::string path = UIMotionLibrary::PathOf(name_);
		std::error_code ec;
		fs::create_directories(ToPath(path).parent_path(), ec);
		std::ofstream file(ToPath(path), std::ios::binary | std::ios::trunc);
		if (!file) {
			if (error) { *error = "cannot write " + path; }
			return false;
		}
		// シーンと同じ書き方（小数は6桁に丸め、数だけの配列は1行。git の差分を読めるように）
		json j = asset_->ToJson();
		SceneSerializer::RoundFloats(j);
		file << SceneSerializer::ToText(nlohmann::ordered_json::parse(j.dump()));
		file.close();
		// 次に名前で引いたときに読み直す（流れている同じ動きは UIMotionLibrary::Poll が書き換えを見て変える）
		UIMotionLibrary::Forget(name_);
		dirty_ = false;
		Log("[UI] saved motion " + path + "\n");
		return true;
	}

	//=============================================================================
	// 時刻と見せ方
	//=============================================================================


	// ===== 時刻を決める =====
	void UIMotionEditor::SetTime(float seconds) {
		const float length = asset_ ? asset_->lengthSeconds : 0.0f;
		time_ = (std::clamp)(seconds, 0.0f, (std::max)(length, 0.0f));
		ApplyPreview();
	}

	// ===== 流している間、時刻を進める =====
	void UIMotionEditor::Tick(float dt) {
		if (!asset_ || !playing_) { return; }
		const float length = asset_->lengthSeconds;
		time_ += dt;
		if (time_ >= length) {
			if (asset_->loop && length > 0.0f) { time_ = std::fmod(time_, length); }
			else { time_ = length; playing_ = false; }
		}
		ApplyPreview();
	}

	// ===== 対象に今の時刻の見た目を重ねる =====
	void UIMotionEditor::ApplyPreview() const {
		if (!asset_) {
			UIMotions::preview = {};
			return;
		}
		UIMotions::preview = { root_ != kInvalidEntity, root_, asset_, time_ };
	}

	// ===== 直した後の印と見せ直し =====
	void UIMotionEditor::Changed() {
		dirty_ = true;
		ApplyPreview();
	}

	//=============================================================================
	// 元に戻す・やり直す
	//=============================================================================


	// ===== 直す前の写しを積む =====
	void UIMotionEditor::PushUndo(const char* kind) {
		if (!asset_) { return; }
		const auto now = std::chrono::steady_clock::now();
		const bool merge = !undo_.empty() && kind == lastUndoKind_ && now - lastUndoTime_ < std::chrono::milliseconds(400);
		lastUndoKind_ = kind;
		lastUndoTime_ = now;
		if (merge) { return; }
		undo_.push_back(asset_->ToJson());
		if (undo_.size() > 200) { undo_.erase(undo_.begin()); }
		redo_.clear();
	}

	// ===== 元に戻す =====
	void UIMotionEditor::Undo() {
		if (!asset_ || undo_.empty()) { return; }
		redo_.push_back(asset_->ToJson());
		std::vector<std::string> problems;
		*asset_ = *UIMotionAsset::Parse(undo_.back(), name_, problems);
		undo_.pop_back();
		lastUndoKind_.clear();
		Changed();
	}

	// ===== やり直す =====
	void UIMotionEditor::Redo() {
		if (!asset_ || redo_.empty()) { return; }
		undo_.push_back(asset_->ToJson());
		std::vector<std::string> problems;
		*asset_ = *UIMotionAsset::Parse(redo_.back(), name_, problems);
		redo_.pop_back();
		lastUndoKind_.clear();
		Changed();
	}

	//=============================================================================
	// 直す（どれも元に戻せる）
	//=============================================================================


	// ===== 長さを変える =====
	void UIMotionEditor::SetLength(float seconds) {
		if (!asset_) { return; }
		PushUndo("length");
		asset_->lengthSeconds = (std::max)(0.0f, seconds);
		time_ = (std::min)(time_, asset_->lengthSeconds);
		Changed();
	}

	// ===== 繰り返すかを変える =====
	void UIMotionEditor::SetLoop(bool loop) { if (asset_) { PushUndo("loop"); asset_->loop = loop; Changed(); } }

	// ===== 最後の値のまま残すかを変える =====
	void UIMotionEditor::SetHold(bool hold) { if (asset_) { PushUndo("hold"); asset_->hold = hold; Changed(); } }

	// ===== ゲームの時間に従うかを変える =====
	void UIMotionEditor::SetGameTime(bool gameTime) { if (asset_) { PushUndo("gameTime"); asset_->gameTime = gameTime; Changed(); } }

	// ===== キーの時刻を変える =====
	int UIMotionEditor::MoveKey(int track, int key, float seconds) {
		if (!asset_ || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return -1; }
		auto& keys = asset_->tracks[track].keys;
		if (key < 0 || key >= static_cast<int>(keys.size())) { return -1; }
		PushUndo("moveKey");
		UIMotionAsset::Key moved = keys[key];
		moved.seconds = (std::max)(0.0f, seconds);
		keys.erase(keys.begin() + key);
		// 同じ時刻のキーがあれば、動かした物で置き換える
		std::erase_if(keys, [&](const UIMotionAsset::Key& k) { return std::abs(k.seconds - moved.seconds) < kSameTime; });
		// upper_bound は時刻の順の並びで、moved より後の最初のキーを指す（そこへ入れれば並びが崩れない）
		auto at = std::upper_bound(keys.begin(), keys.end(), moved.seconds, [](float s, const UIMotionAsset::Key& k) { return s < k.seconds; });
		const int index = static_cast<int>(at - keys.begin());
		keys.insert(at, moved);
		if (moved.seconds > asset_->lengthSeconds) { asset_->lengthSeconds = moved.seconds; }
		Changed();
		return index;
	}

	// ===== キーの緩急を変える =====
	bool UIMotionEditor::SetEase(int track, int key, const std::string& ease) {
		if (!asset_ || !UIEase::IsKnown(ease) || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return false; }
		auto& keys = asset_->tracks[track].keys;
		if (key < 0 || key >= static_cast<int>(keys.size())) { return false; }
		PushUndo("ease");
		keys[key].ease = ease;
		Changed();
		return true;
	}

	// ===== キーを消す =====
	bool UIMotionEditor::RemoveKey(int track, int key) {
		if (!asset_ || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return false; }
		auto& keys = asset_->tracks[track].keys;
		if (key < 0 || key >= static_cast<int>(keys.size())) { return false; }
		PushUndo("removeKey");
		keys.erase(keys.begin() + key);
		// キーの無いトラックは残さない
		if (keys.empty()) { asset_->tracks.erase(asset_->tracks.begin() + track); }
		Changed();
		return true;
	}

	// ===== トラックを消す =====
	bool UIMotionEditor::RemoveTrack(int track) {
		if (!asset_ || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return false; }
		PushUndo("removeTrack");
		asset_->tracks.erase(asset_->tracks.begin() + track);
		Changed();
		return true;
	}

	// ===== キーを打つ =====
	int UIMotionEditor::SetKey(const std::string& target, UIChannel::Id channel, float seconds, const UIMotionAsset::Value& value) {
		if (!asset_) { return -1; }

		// --- トラックを探す（無ければ作る） ---
		int index = -1;
		for (int i = 0; i < static_cast<int>(asset_->tracks.size()); ++i) {
			if (asset_->tracks[i].target == target && asset_->tracks[i].channel == channel) { index = i; break; }
		}
		if (index < 0) {
			UIMotionAsset::Track track;
			track.target = target;
			track.channel = channel;
			track.mode = UIMotionAsset::DefaultMode(channel);
			asset_->tracks.push_back(std::move(track));
			index = static_cast<int>(asset_->tracks.size()) - 1;
		}

		// --- 同じ時刻のキーがあれば書き換える ---
		auto& keys = asset_->tracks[index].keys;
		for (UIMotionAsset::Key& k : keys) {
			if (std::abs(k.seconds - seconds) < kSameTime) {
				k.value = value;
				Changed();
				return index;
			}
		}

		// --- 無ければ時刻の順の位置に入れる ---
		UIMotionAsset::Key key;
		key.seconds = seconds;
		key.value = value;
		auto at = std::upper_bound(keys.begin(), keys.end(), seconds, [](float s, const UIMotionAsset::Key& k) { return s < k.seconds; });
		keys.insert(at, key);
		if (seconds > asset_->lengthSeconds) { asset_->lengthSeconds = seconds; }
		Changed();
		return index;
	}

	// ===== キーの値を変える =====
	bool UIMotionEditor::SetKeyValue(int track, int key, const UIMotionAsset::Value& value) {
		if (!asset_ || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return false; }
		auto& keys = asset_->tracks[track].keys;
		if (key < 0 || key >= static_cast<int>(keys.size())) { return false; }
		PushUndo("keyValue");
		keys[key].value = value;
		Changed();
		return true;
	}

	// ===== キーの時刻と値を一緒に動かす =====
	int UIMotionEditor::DragKey(int track, int key, float seconds, const UIMotionAsset::Value& value) {
		if (!asset_ || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return -1; }
		auto& keys = asset_->tracks[track].keys;
		if (key < 0 || key >= static_cast<int>(keys.size())) { return -1; }
		PushUndo("dragKey");
		UIMotionAsset::Key moved = keys[key];
		moved.seconds = (std::max)(0.0f, seconds);
		moved.value = value;
		keys.erase(keys.begin() + key);
		// 同じ時刻のキーは置き換える（重なった2つを1つに）
		std::erase_if(keys, [&](const UIMotionAsset::Key& k) { return std::abs(k.seconds - moved.seconds) < kSameTime; });
		auto at = std::upper_bound(keys.begin(), keys.end(), moved.seconds, [](float s, const UIMotionAsset::Key& k) { return s < k.seconds; });
		const int index = static_cast<int>(at - keys.begin());
		keys.insert(at, moved);
		if (moved.seconds > asset_->lengthSeconds) { asset_->lengthSeconds = moved.seconds; }
		Changed();
		return index;
	}

	// ===== 今のカーブの値でキーを足す =====
	int UIMotionEditor::AddKey(int track, float seconds) {
		if (!asset_ || track < 0 || track >= static_cast<int>(asset_->tracks.size())) { return -1; }
		const UIMotionAsset::Track& t = asset_->tracks[track];
		const UIMotionAsset::Value value = UIMotionAsset::Evaluate(t, seconds);
		PushUndo("addKey");
		const std::string target = t.target;
		const UIChannel::Id channel = t.channel;
		SetKey(target, channel, seconds, value);
		for (int i = 0; i < static_cast<int>(asset_->tracks[track].keys.size()); ++i) {
			if (std::abs(asset_->tracks[track].keys[i].seconds - seconds) < kSameTime) { return i; }
		}
		return -1;
	}

	//=============================================================================
	// 録画
	//=============================================================================


	// ===== root から子の名前の道筋を作る =====
	bool UIMotionEditor::PathFrom(World& world, const Entity& entity, std::string& out) const {
		std::vector<std::string> names;
		const Entity* e = &entity;
		for (int depth = 0; e && depth < 64; ++depth) {
			if (e->GetId() == root_) {
				out.clear();
				for (auto it = names.rbegin(); it != names.rend(); ++it) {
					if (!out.empty()) { out += "/"; }
					out += *it;
				}
				return true;
			}
			names.push_back(BaseName(e->GetName()));
			const UIRectComponent* rect = e->Get<UIRectComponent>();
			if (!rect || rect->parent.empty()) { return false; }
			const Entity* parent = world.FindByName(rect->parent);
			e = parent == e ? nullptr : parent;
		}
		return false;
	}

	// ===== 録画できるか =====
	bool UIMotionEditor::CanRecord(World& world, const Entity& entity) const {
		std::string path;
		return asset_ && recording_ && entity.Has<UIRectComponent>() && PathFrom(world, entity, path);
	}

	// ===== この時刻の見た目 =====
	UIShown UIMotionEditor::ShownAt(const Entity& entity, const std::string& path, float seconds) const {
		UIShown shown = UIShown::FromAuthored(entity);
		if (!asset_) { return shown; }
		for (const UIMotionAsset::Track& track : asset_->tracks) {
			if (track.target != path || track.keys.empty()) { continue; }
			UIMotionAsset::ApplyTo(shown, track.channel, track.mode, UIMotionAsset::Evaluate(track, seconds));
		}
		return shown;
	}

	// ===== 録画の入れ替えを始める =====
	std::unique_ptr<UIEditRedirect> UIMotionEditor::BeginRecord(World& world, Entity& entity) {
		std::string path;
		if (!asset_ || !recording_ || !entity.Has<UIRectComponent>() || !PathFrom(world, entity, path)) { return nullptr; }
		return std::make_unique<RecordScope>(*this, entity, path);
	}

	// ===== 部品に今の時刻の見た目を入れる =====
	UIMotionEditor::RecordScope::RecordScope(UIMotionEditor& editor, Entity& entity, std::string path)
		: editor_(&editor), entity_(&entity), path_(std::move(path)) {
		authored_ = UIShown::FromAuthored(entity);
		wanted_ = editor.ShownAt(entity, path_, editor.Time());
		for (const UIChannel::Info& info : UIChannel::All()) {
			if (UIChannel::Applies(entity, info.id)) { UIChannel::Store(entity, info.id, wanted_); }
		}
	}

	// ===== 壊すときに終える =====
	UIMotionEditor::RecordScope::~RecordScope() { End(); }

	// ===== 変わった値をキーにして部品を戻す =====
	void UIMotionEditor::RecordScope::End() {
		if (ended_) { return; }
		ended_ = true;

		// --- 変わった値をキーにする ---
		Entity& entity = *entity_;
		const UIShown edited = UIShown::FromAuthored(entity);
		const float time = editor_->Time();
		bool pushed = false;
		for (const UIChannel::Info& info : UIChannel::All()) {
			if (!UIChannel::Applies(entity, info.id)) { continue; }
			if (UIChannel::Same(UIChannel::Read(edited, info.id), UIChannel::Read(wanted_, info.id))) { continue; }
			if (!pushed) { editor_->PushUndo("record"); pushed = true; }
			// トラックの重ね方で、保存してある値からのずれに直してキーにする
			bool hasTrack = false;
			UIMotionAsset::Mode mode = UIMotionAsset::DefaultMode(info.id);
			for (const UIMotionAsset::Track& t : editor_->Asset()->tracks) {
				if (t.target == path_ && t.channel == info.id) { hasTrack = true; mode = t.mode; }
			}
			if (!hasTrack && time > kSameTime) {
				// 新しいトラックを途中で作ったら、頭は「何もしない」値から
				editor_->SetKey(path_, info.id, 0.0f, UIMotionAsset::Identity(info.id, mode, authored_));
			}
			editor_->SetKey(path_, info.id, time, UIMotionAsset::Relative(info.id, mode, edited, authored_));
		}

		// --- 部品を保存してある値に戻す ---
		for (const UIChannel::Info& info : UIChannel::All()) {
			if (UIChannel::Applies(entity, info.id)) { UIChannel::Store(entity, info.id, authored_); }
		}
	}
}
