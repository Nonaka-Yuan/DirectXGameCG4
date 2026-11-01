#pragma once
#include "EditorHistory.h"
#include "World.h"
#include <vector>

namespace EwanEngine {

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

		State GetState() const { return state_; }
		/// <summary>再生中か一時停止中（停止の戻り先がある）</summary>
		bool InPlay() const { return state_ != State::kEditing; }
		bool IsPaused() const { return state_ == State::kPaused; }

		/// <summary>編集中なら写してから再生、一時停止中なら続きから（次の更新の頭で）</summary>
		void RequestPlay() { request_ = Request::kPlay; }
		/// <summary>写しへ戻して編集中に（次の更新の頭で）</summary>
		void RequestStop() { request_ = Request::kStop; }
		/// <summary>再生中なら一時停止（すぐ。構造は変えない）</summary>
		void Pause() { if (state_ == State::kPlaying) { state_ = State::kPaused; } }
		/// <summary>一時停止中なら、次の更新1回だけ進める</summary>
		void Step() { if (state_ == State::kPaused) { ++stepsPending_; } }

		/// <summary>予約した再生・停止を行う。更新の頭で呼ぶ</summary>
		void ApplyPending(World& world, EditorHistory& history);

		/// <summary>この更新でゲームを進めるか（コマ送りはここで1つ使う）。ApplyPending の後に1回だけ呼ぶ</summary>
		bool ConsumeSimulationStep();

		/// <summary>`ids` の物の Transform を停止の戻り先へ写す。写した数（再生中でない・写しに無い物は数えない）</summary>
		int KeepTransforms(const World& world, const std::vector<EntityId>& ids);

		/// <summary>シーンを読み直した・別のシーンを開いた。写しは前のシーンの物なので捨てて、編集中に</summary>
		void Discard(EditorHistory& history);

	private:
		enum class Request { kNone, kPlay, kStop };

		State state_ = State::kEditing;
		Request request_ = Request::kNone;
		int stepsPending_ = 0;
		/// <summary>再生を始めたときの World（作った順）</summary>
		std::vector<EditorHistory::Snapshot> snapshot_;
		/// <summary>再生を始めたときの時間（ゲームがスローにしたまま止めても戻るように）</summary>
		GameClock clock_;
	};
}
