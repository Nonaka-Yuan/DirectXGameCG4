#include "PlayMode.h"
#include "Base/Logger.h"
#include "Registry.h"
#include <algorithm>

namespace EwanEngine {

	void PlayMode::ApplyPending(World& world, EditorHistory& history) {
		const Request request = request_;
		request_ = Request::kNone;

		if (request == Request::kPlay) {
			if (state_ == State::kPaused) {
				state_ = State::kPlaying;
			} else if (state_ == State::kEditing) {
				// 作った順のまま写す（作り直したときに、親が子より先に来るように）
				snapshot_.clear();
				snapshot_.reserve(world.GetEntities().size());
				for (const auto& entity : world.GetEntities()) { snapshot_.push_back(EditorHistory::Capture(*entity)); }
				clock_ = world.Clock();
				history.BeginPlayMark();
				state_ = State::kPlaying;
				stepsPending_ = 0;
				Log("[ECS] play (" + std::to_string(snapshot_.size()) + " entities saved for stop)\n");
			}
		} else if (request == Request::kStop && state_ != State::kEditing) {
			// 消す予約も含めて全部すぐ消し、写しから同じ番号で作り直す
			world.Clear();
			for (const EditorHistory::Snapshot& s : snapshot_) { EditorHistory::Restore(world, s); }
			world.Clock() = clock_;
			history.EndPlayMark();
			Log("[ECS] stop (restored " + std::to_string(snapshot_.size()) + " entities)\n");
			snapshot_.clear();
			state_ = State::kEditing;
			stepsPending_ = 0;
		}
	}

	bool PlayMode::ConsumeSimulationStep() {
		if (state_ == State::kPlaying) { return true; }
		if (state_ == State::kPaused && stepsPending_ > 0) {
			--stepsPending_;
			return true;
		}
		return false;
	}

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

	void PlayMode::Discard(EditorHistory& history) {
		history.EndPlayMark();
		snapshot_.clear();
		state_ = State::kEditing;
		request_ = Request::kNone;
		stepsPending_ = 0;
	}
}
