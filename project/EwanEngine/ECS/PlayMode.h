#pragma once
#include <memory>
#include <string>
#include <vector>

#include "EditorHistory.h"
#include "World.h"

namespace EwanEngine {

	//=============================================================================
	// 停止の戻り先（PlayOrigin）
	//=============================================================================


	/// <summary>
	/// 停止の戻り先（再生を始めたシーンの、再生する前の姿）。**再生したまま別のシーンへ移るとき、次のシーンへ渡していく。**
	/// </summary>
	/// <remarks>
	/// 移った先で停止すると、このシーンのファイルを開き直して、World・時間・GameState・元に戻すの履歴を再生する前へ戻す（Unity と同じ）。
	/// </remarks>
	struct PlayOrigin {
		std::string scenePath;
		std::vector<std::string> systemNames;
		/// <summary>再生を始めたときの World（作った順・番号つき）</summary>
		std::vector<EditorHistory::Snapshot> entities;
		GameClock clock;
		nlohmann::json gameState;
		/// <summary>再生を始めたシーンの、元に戻すの履歴（再生の印つき）</summary>
		EditorHistory history;
	};
}

namespace EwanEngine {

	//=============================================================================
	// 再生・一時停止・停止（PlayMode）
	//=============================================================================


	/// <summary>
	/// エディタの再生・一時停止・コマ送り・停止（Unity の Play / Pause / Step と同じ。TomoEngine の Play Mode を参考にした）。
	/// </summary>
	/// <remarks>
	/// - **再生**: 今の World を全部写して（`EditorHistory::Capture` と同じ形・番号つき）から、ゲームを進める。
	/// - **停止**: World を消して、写しから**同じ番号で**作り直す。再生中に動いた物・出た物・消えた物は全部、再生する前に戻る。
	///   番号が同じなので、描画の分身（モデル）は読み直さずに済み、再生する前の「元に戻す」の履歴もそのまま使える
	///   （再生中に積んだ手順は外す。`EditorHistory::EndPlayMark`）。
	/// - **一時停止・コマ送り**: 止めている間はゲームを進めない。コマ送りは1回の更新だけ進める。
	/// - **持ち帰り**: 再生中に動かした物の Transform を、停止の戻り先（写し）へ写す（Unreal の Keep Simulation Changes）。
	///   再生中に出た物は写しに無いので持ち帰れない。
	/// - 止めている間（編集中・一時停止）は `ISystem::RunsWhileStopped` のシステムだけが回る（行列・カメラ・描画の準備・UI）。
	/// - **再生と停止は構造を変える（全部作り直す）ので、予約して更新の頭（`ApplyPending`）で行う。**
	/// - 再生中はシーンを保存しない（走った後の位置が焼かれると、次に開いたときに壊れている）。
	/// </remarks>
	class PlayMode {
	public:
		enum class State { kEditing, kPlaying, kPaused };

		// --- 今の状態 ---
		State GetState() const { return state_; }
		/// <summary>再生中か一時停止中（停止の戻り先がある）</summary>
		bool InPlay() const { return state_ != State::kEditing; }
		bool IsPaused() const { return state_ == State::kPaused; }

		// --- 再生・停止を頼む ---
		/// <summary>編集中なら写してから再生、一時停止中なら続きから（次の更新の頭で）</summary>
		void RequestPlay() { request_ = Request::kPlay; }
		/// <summary>写しへ戻して編集中に（次の更新の頭で）</summary>
		void RequestStop() { request_ = Request::kStop; }
		/// <summary>再生中なら一時停止（すぐ。構造は変えない）</summary>
		void Pause() { if (state_ == State::kPlaying) { state_ = State::kPaused; } }
		/// <summary>一時停止中なら、次の更新1回だけ進める</summary>
		void Step() { if (state_ == State::kPaused) { ++stepsPending_; } }

		// --- 更新の頭で行う ---
		/// <summary>予約した再生・停止を行う。更新の頭で呼ぶ</summary>
		void ApplyPending(World& world, EditorHistory& history);

		/// <summary>この更新でゲームを進めるか（コマ送りはここで1つ使う）。ApplyPending の後に1回だけ呼ぶ</summary>
		bool ConsumeSimulationStep();

		// --- 持ち帰り・捨てる ---
		/// <summary>`ids` の物の Transform を停止の戻り先へ写す。写した数（再生中でない・写しに無い物は数えない）</summary>
		int KeepTransforms(const World& world, const std::vector<EntityId>& ids);

		/// <summary>シーンを読み直した・別のシーンを開いた。写しは前のシーンの物なので捨てて、編集中に</summary>
		void Discard(EditorHistory& history);

		// --- 再生したまま別のシーンへ移る ---
		/// <summary>
		/// 再生中なら停止の戻り先を取り出して編集中に（シーンを出るときに、次のシーンへ渡すため）。再生中でなければ null。
		/// ここで再生を始めたなら、今の履歴も戻り先へ移す（`history` は空になる）
		/// </summary>
		std::unique_ptr<PlayOrigin> HandOver(EditorHistory& history, const std::string& scenePath, const std::vector<std::string>& systemNames);
		/// <summary>前のシーンから渡された戻り先を持って、再生中から始める</summary>
		void Continue(std::unique_ptr<PlayOrigin> origin);
		/// <summary>停止を頼まれていて、戻り先が別のシーン（このシーンでは戻せない）</summary>
		bool WantsStopToOtherScene() const { return request_ == Request::kStop && foreign_ != nullptr; }
		/// <summary>別のシーンの戻り先を取り出して編集中に（そのシーンを開き直して戻す）</summary>
		std::unique_ptr<PlayOrigin> TakeOtherSceneOrigin();
		/// <summary>戻り先が別のシーンか（再生したまま移ってきた）</summary>
		bool CameFromOtherScene() const { return foreign_ != nullptr; }

	private:
		enum class Request { kNone, kPlay, kStop };

		State state_ = State::kEditing;
		Request request_ = Request::kNone;
		int stepsPending_ = 0;
		/// <summary>再生を始めたときの World（作った順）</summary>
		std::vector<EditorHistory::Snapshot> snapshot_;
		/// <summary>再生を始めたときの時間（ゲームがスローにしたまま止めても戻るように）</summary>
		GameClock clock_;
		/// <summary>再生を始めたときの GameState（再生中に増えた点数を次の再生に持ち越さない）</summary>
		nlohmann::json gameState_;
		/// <summary>再生したまま移ってきたときの、前のシーンの戻り先（このシーンの写しは持たない）</summary>
		std::unique_ptr<PlayOrigin> foreign_;
	};
}
