#pragma once
#include <array>
#include <cstdint>

#include <Windows.h>

namespace EwanEngine {

	/// <summary>ゲームの更新は常にこの頻度。技のフレーム数もアニメーションも、これを1フレームとして数えます</summary>
	inline constexpr int kFixedUpdateRate = 60;
	inline constexpr float kFixedDeltaTime = 1.0f / static_cast<float>(kFixedUpdateRate);

	/// <summary>
	/// 更新（60Hz固定）と描画（モニタ次第）の歩調を合わせる役。
	/// </summary>
	/// <remarks>
	/// **更新の回数を描画の回数から切り離します。** 144Hz のモニタでも更新は毎秒60回で、
	/// 更新の無い描画は同じ状態をもう一度描くだけです。
	///
	/// 描画が60を割ったときは、既定では**追いつかずにスローになります**（`maxUpdatesPerFrame = 1`）。
	/// 1回の描画で2回更新すると、`GPUParticle` の発生指示（アップロードヒープの定数）が
	/// GPUが読む前に2回目で上書きされ、バーストが消えるためです。
	/// </remarks>
	class FrameTimer {
	public:
		// --- 設定 ---
		struct Settings {
			/// <summary>垂直同期。切るとモニタを待たずに描きます（ティアリングが出ることがあります）</summary>
			bool vsync = true;
			/// <summary>垂直同期のとき、何回ぶんの書き換えを待つか。60Hzのモニタで2なら30fps</summary>
			int syncInterval = 1;
			/// <summary>
			/// 測った間隔がリフレッシュの整数倍に近ければ、その値に揃える。
			/// </summary>
			/// <remarks>
			/// 60Hzのモニタでは1回の描画がほぼちょうど1更新ぶんなので、測定の揺れだけで
			/// 「0回 → 2回」とずれることがあります。揃えると毎回きっちり1回になります。
			/// </remarks>
			bool snapToRefresh = true;
			/// <summary>描画の上限（0で無制限）。垂直同期を切ったときに効きます</summary>
			int renderFpsCap = 0;
			/// <summary>1回の描画のあいだに回す更新の上限</summary>
			int maxUpdatesPerFrame = 1;
		};

		// --- 初期化・終了 ---
		static FrameTimer* GetInstance();

		void Initialize();
		void Finalize();

		// --- フレームの始まりと終わり ---
		/// <summary>
		/// フレームの頭で呼びます。今回回すべき更新の回数を返します（0もありえます）。
		/// </summary>
		/// <remarks>Present の同期間隔もここで `GraphicsDevice` へ渡します。</remarks>
		int BeginFrame();

		/// <summary>Present の後で呼びます。描画の上限があれば、ここで待ちます。</summary>
		void EndFrame();

		// --- 取得 ---
		/// <summary>Present に渡す同期間隔。垂直同期が切れていれば0</summary>
		uint32_t GetSyncInterval() const;

		/// <summary>
		/// 描画したフレームの通し番号（`BeginFrame` のたびに1増える）。
		/// </summary>
		/// <remarks>
		/// 「このフレームのGPUの仕事が終わったか」の判定に使います。
		/// GPU は最大2フレーム遅れて描く（`GraphicsDevice::kFramesInFlight`）ので、番号が2つ進めばそのフレームの仕事は終わっています。
		/// </remarks>
		uint64_t GetFrameCount() const { return frameCount_; }

		Settings& GetSettings() { return settings_; }

		// --- エディタ（ImGui） ---
		void DrawImGui();

	private:
		// --- シングルトン ---
		FrameTimer() = default;
		~FrameTimer() = default;
		FrameTimer(const FrameTimer&) = delete;
		FrameTimer& operator=(const FrameTimer&) = delete;

		// --- 時間を測る・待つ ---
		int64_t Now() const;
		double ToSeconds(int64_t ticks) const { return static_cast<double>(ticks) / static_cast<double>(frequency_); }

		/// <summary>ウィンドウが乗っているモニタのリフレッシュレート。取れなければ0</summary>
		int QueryRefreshRate() const;

		/// <summary>間隔をリフレッシュの整数倍へ揃えます。遠ければそのまま返します</summary>
		double SnapToRefresh(double seconds) const;

		/// <summary>指定の時刻まで待ちます。大半は眠り、最後の少しだけ回して待ちます</summary>
		void WaitUntil(int64_t target) const;

		// --- 持っている物 ---
		Settings settings_;

		uint64_t frameCount_ = 0;

		int64_t frequency_ = 1;
		int64_t frameStart_ = 0;
		int64_t nextCapTarget_ = 0;
		int lastCap_ = 0;

		/// <summary>まだ消化していない時間（秒）。1更新ぶん溜まるたびに1回更新します</summary>
		double accumulator_ = 0.0;

		/// <summary>高分解能の待機タイマー。作れない古いWindowsでは null で、代わりに Sleep を使います</summary>
		HANDLE waitTimer_ = nullptr;
		bool usesTimePeriod_ = false;

		int refreshHz_ = 0;
		int64_t lastRefreshQuery_ = 0;

		// --- 表示用の計測 ---
		int lastUpdates_ = 0;
		double lastFrameSeconds_ = 0.0;
		/// <summary>追いつけずに時間を捨てたフレームの数（スローになった回数）</summary>
		int lateFrames_ = 0;

		int64_t statsStart_ = 0;
		int statsFrames_ = 0;
		int statsUpdates_ = 0;
		float renderFps_ = 0.0f;
		float updatesPerSecond_ = 0.0f;

		static constexpr size_t kHistorySize = 180;
		std::array<float, kHistorySize> frameMsHistory_{};
		size_t historyOffset_ = 0;
	};
}
