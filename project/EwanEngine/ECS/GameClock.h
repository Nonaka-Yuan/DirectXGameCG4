#pragma once
#include <algorithm>
#include <cmath>

#include "Base/FrameTimer.h"

namespace EwanEngine {

	/// <summary>
	/// ゲームの時間（World ごとに1つ）。**更新は固定の刻み（`kFixedDeltaTime` 秒）で回り、動く物は「毎秒の値 × DeltaTime」で進める。**
	/// </summary>
	/// <remarks>
	/// - 刻みは一定なので、同じ入力なら同じ結果になる（自動テストが毎回同じに通る）。
	/// - **時間は秒でもフレームでも書ける。** 1フレーム ＝ 1/60 秒のゲームの時間（`kFrameSeconds`。刻みの細かさとは別）。
	///   格闘の発生・持続・硬直はフレームで書き、`FrameDelta`（この更新で進んだフレーム数）を足して数える。
	/// - **スロー**: `timeScale` を掛ける。刻みの回数はそのまま、1回の DeltaTime が小さくなる（0.5 なら、1フレームに更新2回）。
	/// - **ヒットストップ**: 決めたフレーム数だけ DeltaTime を 0 にする。数えるのは**実際のフレーム**（スロー中でも長さは同じ）。
	/// - エディタで止めている間は 0（`World::IsSimulating` が false）。
	/// - 入力の猶予のように「人の手の速さ」で決まる物は、スローに左右されない `UnscaledDeltaTime` で数える。
	/// </remarks>
	class GameClock {
	public:
		// --- 秒とフレーム ---
		/// <summary>1フレーム（60fps 基準）の秒。フレームで書いた値を秒に直すときに使う</summary>
		static constexpr float kFrameSeconds = 1.0f / 60.0f;

		/// <summary>秒を更新の回数に（いちばん近い回数。最低1回）。テストや窓口で「何秒押す・待つ」を数えるのに使う</summary>
		static int SecondsToUpdates(double seconds) {
			// std::lround: いちばん近い整数に丸める（0.5 は 0 から遠い方へ）
			return (std::max)(1, static_cast<int>(std::lround(seconds / static_cast<double>(kFixedDeltaTime))));
		}

		// --- 進める ---
		/// <summary>更新1回の頭で呼ぶ（シーンが呼ぶ）。`simulating` が false（エディタで止めている）なら時間は進まない</summary>
		void BeginTick(bool simulating) {
			if (!simulating) {
				deltaTime_ = 0.0f;
				unscaledDeltaTime_ = 0.0f;
				return;
			}
			unscaledDeltaTime_ = kFixedDeltaTime;
			unscaledTime_ += unscaledDeltaTime_;
			if (hitStopSeconds_ > 0.0f) {
				// ヒットストップは実際の時間で数える（スロー中でも長さが変わらない）
				hitStopSeconds_ = (std::max)(hitStopSeconds_ - unscaledDeltaTime_, 0.0f);
				deltaTime_ = 0.0f;
				return;
			}
			deltaTime_ = kFixedDeltaTime * timeScale_;
			time_ += deltaTime_;
		}

		// --- 読む ---
		/// <summary>この更新で進むゲームの時間（秒）。スロー・ヒットストップ・エディタの停止が効く</summary>
		float DeltaTime() const { return deltaTime_; }
		/// <summary>この更新で進んだフレーム数（等速で 1、スロー 0.5 で 0.5、ヒットストップ中は 0）</summary>
		float FrameDelta() const { return deltaTime_ / kFrameSeconds; }
		/// <summary>スローとヒットストップに左右されない、この更新の秒（入力の猶予など）。エディタで止めている間は 0</summary>
		float UnscaledDeltaTime() const { return unscaledDeltaTime_; }
		/// <summary>ゲームを始めてからのゲームの時間（秒）</summary>
		double Time() const { return time_; }
		double UnscaledTime() const { return unscaledTime_; }

		// --- スロー・ヒットストップ ---
		float TimeScale() const { return timeScale_; }
		/// <summary>時間の速さ（1 = 等速、0.5 = 半分、0 = 止める）。負は 0 にする</summary>
		void SetTimeScale(float scale) { timeScale_ = (std::max)(scale, 0.0f); }

		/// <summary>実際のフレームで `frames` の間、ゲームの時間を止める（もう止まっていれば長いほう）</summary>
		void HitStop(float frames) { hitStopSeconds_ = (std::max)(hitStopSeconds_, frames * kFrameSeconds); }
		bool IsHitStopped() const { return hitStopSeconds_ > 0.0f; }

	private:
		float deltaTime_ = 0.0f;
		float unscaledDeltaTime_ = 0.0f;
		double time_ = 0.0;
		double unscaledTime_ = 0.0;
		float timeScale_ = 1.0f;
		float hitStopSeconds_ = 0.0f;
	};
}
