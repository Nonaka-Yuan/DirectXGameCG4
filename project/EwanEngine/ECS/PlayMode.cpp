#include "PlayMode.h"

#include <algorithm>

#include "Base/Logger.h"
#include "GameState.h"
#include "GameFlow.h"
#include "Audio/GameAudio.h"
#include "Registry.h"

namespace EwanEngine {

	//=============================================================================
	// 再生・停止
	//=============================================================================


	// ===== 予約した再生・停止を行う =====
	void PlayMode::ApplyPending(World& world, EditorHistory& history) {
		const Request request = request_;
		request_ = Request::kNone;

		if (request == Request::kPlay) {
			// --- 再生: 一時停止なら続きから、編集中なら写してから ---
			if (state_ == State::kPaused) {
				state_ = State::kPlaying;
			} else if (state_ == State::kEditing) {
				// 作った順のまま写す（作り直したときに、親が子より先に来るように）
				snapshot_.clear();
				snapshot_.reserve(world.GetEntities().size());
				for (const auto& entity : world.GetEntities()) { snapshot_.push_back(EditorHistory::Capture(*entity)); }
				clock_ = world.Clock();
				gameState_ = GameState::All();
				GameFlow::ApplyDefaults(false);
				history.BeginPlayMark();
				state_ = State::kPlaying;
				stepsPending_ = 0;
				Log("[ECS] play (" + std::to_string(snapshot_.size()) + " entities saved for stop)\n");
			}
		} else if (request == Request::kStop && state_ != State::kEditing && !foreign_) {
			// --- 停止: 写しへ戻す ---
			// 消す予約も含めて全部すぐ消し、写しから同じ番号で作り直す
			GameAudio::StopAll();
			world.Clear();
			for (const EditorHistory::Snapshot& s : snapshot_) { EditorHistory::Restore(world, s); }
			world.Clock() = clock_;
			GameState::Replace(gameState_);
			history.EndPlayMark();
			Log("[ECS] stop (restored " + std::to_string(snapshot_.size()) + " entities)\n");
			snapshot_.clear();
			state_ = State::kEditing;
			stepsPending_ = 0;
		}
	}

	// ===== この更新でゲームを進めるか =====
	bool PlayMode::ConsumeSimulationStep() {
		if (state_ == State::kPlaying) { return true; }
		if (state_ == State::kPaused && stepsPending_ > 0) {
			--stepsPending_;
			return true;
		}
		return false;
	}

	// ===== Transform を停止の戻り先へ持ち帰る =====
	int PlayMode::KeepTransforms(const World& world, const std::vector<EntityId>& ids) {
		if (!InPlay()) { return 0; }
		const ComponentRegistry::Info* transformInfo = ComponentRegistry::FindByName("Transform");
		if (!transformInfo) { return 0; }
		int kept = 0;
		for (EntityId id : ids) {
			const Entity* entity = world.Find(id);
			auto it = std::find_if(snapshot_.begin(), snapshot_.end(), [id](const EditorHistory::Snapshot& s) { return s.id == id; });
			// 再生中に出た物は戻り先に居ないので持ち帰れない
			if (!entity || it == snapshot_.end() || !entity->GetRaw(transformInfo->id)) { continue; }
			// Transform だけを今の値に差し替える（ほかの部品は再生する前のまま）
			const EditorHistory::Snapshot now = EditorHistory::Capture(*entity);
			it->components["Transform"] = now.components.at("Transform");
			++kept;
		}
		if (kept > 0) { Log("[ECS] kept " + std::to_string(kept) + " transform(s) for stop\n"); }
		return kept;
	}

	//=============================================================================
	// 再生したまま別のシーンへ移る
	//=============================================================================


	// ===== 停止の戻り先を次のシーンへ渡す =====
	std::unique_ptr<PlayOrigin> PlayMode::HandOver(EditorHistory& history, const std::string& scenePath, const std::vector<std::string>& systemNames) {
		if (!InPlay()) { return nullptr; }
		std::unique_ptr<PlayOrigin> origin = std::move(foreign_);
		if (!origin) {
			// ここで再生を始めた。戻り先はこのシーン
			origin = std::make_unique<PlayOrigin>();
			origin->scenePath = scenePath;
			origin->systemNames = systemNames;
			origin->entities = std::move(snapshot_);
			origin->clock = clock_;
			origin->gameState = std::move(gameState_);
			origin->history = std::move(history);
			history = EditorHistory();
		}
		snapshot_.clear();
		state_ = State::kEditing;
		request_ = Request::kNone;
		stepsPending_ = 0;
		return origin;
	}

	// ===== 前のシーンの戻り先を持って再生を続ける =====
	void PlayMode::Continue(std::unique_ptr<PlayOrigin> origin) {
		if (!origin) { return; }
		foreign_ = std::move(origin);
		snapshot_.clear();
		state_ = State::kPlaying;
		request_ = Request::kNone;
		stepsPending_ = 0;
		Log("[ECS] play continues from another scene (stop returns to " + foreign_->scenePath + ")\n");
	}

	// ===== 別のシーンの戻り先を取り出す =====
	std::unique_ptr<PlayOrigin> PlayMode::TakeOtherSceneOrigin() {
		std::unique_ptr<PlayOrigin> origin = std::move(foreign_);
		state_ = State::kEditing;
		request_ = Request::kNone;
		stepsPending_ = 0;
		return origin;
	}

	//=============================================================================
	// 写しを捨てる
	//=============================================================================


	// ===== 写しを捨てて編集中に戻す =====
	void PlayMode::Discard(EditorHistory& history) {
		history.EndPlayMark();
		foreign_.reset();
		snapshot_.clear();
		state_ = State::kEditing;
		request_ = Request::kNone;
		stepsPending_ = 0;
	}
}
