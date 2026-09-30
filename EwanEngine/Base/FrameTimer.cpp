#include "FrameTimer.h"
#include "Base/DirectXCommon.h"
#include "Base/WinApp.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <timeapi.h>

#pragma comment(lib, "winmm.lib")

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace EwanEngine {

	namespace {
		constexpr double kStepSeconds = 1.0 / static_cast<double>(kFixedUpdateRate);

		/// <summary>
		/// 持ち越しの基準位置（1更新ぶんに対する割合）。
		/// </summary>
		/// <remarks>
		/// **半分にしておくと、測定の揺れに前後どちらへも半フレームぶんの余裕ができます。**
		/// 0付近だと短い側の揺れで「更新0回」の描画が出て、1付近だと長い側の揺れで
		/// 「2回ぶん溜まった（＝遅れ）」扱いになります。
		/// </remarks>
		constexpr double kAccumulatorPhase = 0.5;

		/// <summary>リフレッシュの整数倍からこれ以内なら、その値に揃える</summary>
		constexpr double kSnapToleranceSeconds = 0.0005;

		/// <summary>残りがこれを切ったら眠らずに回して待つ。眠りは起きるのが遅れることがあるため</summary>
		constexpr double kSpinSeconds = 0.0015;

		/// <summary>リフレッシュレートを測り直す間隔。ウィンドウを別のモニタへ動かしたときのため</summary>
		constexpr double kRefreshQueryIntervalSeconds = 1.0;

		/// <summary>表示用の平均を取る区間</summary>
		constexpr double kStatsIntervalSeconds = 0.5;
	}

	FrameTimer* FrameTimer::GetInstance() {
		static FrameTimer instance;
		return &instance;
	}

	void FrameTimer::Initialize() {
		LARGE_INTEGER frequency{};
		QueryPerformanceFrequency(&frequency);
		frequency_ = frequency.QuadPart;

		waitTimer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
		if (waitTimer_ == nullptr) {
			// 高分解能タイマーが無い（Windows 10 1803 より前）。Sleep の刻みを1msまで細かくする
			timeBeginPeriod(1);
			usesTimePeriod_ = true;
		}

		// 0は「まだ1フレームも測っていない」。初回は読み込みにかかった時間を数えないため
		frameStart_ = 0;
		accumulator_ = kStepSeconds * kAccumulatorPhase;

		refreshHz_ = QueryRefreshRate();
		lastRefreshQuery_ = Now();
	}

	void FrameTimer::Finalize() {
		if (waitTimer_ != nullptr) {
			CloseHandle(waitTimer_);
			waitTimer_ = nullptr;
		}
		if (usesTimePeriod_) {
			timeEndPeriod(1);
			usesTimePeriod_ = false;
		}
	}

	int FrameTimer::BeginFrame() {
		++frameCount_;
		const int64_t now = Now();

		if (frameStart_ == 0) {
			// 初回はちょうど1更新ぶん経ったことにする
			frameStart_ = now - static_cast<int64_t>(kStepSeconds * static_cast<double>(frequency_));
			statsStart_ = now;
		}

		double seconds = ToSeconds(now - frameStart_);
		frameStart_ = now;
		lastFrameSeconds_ = seconds;

		if (ToSeconds(now - lastRefreshQuery_) >= kRefreshQueryIntervalSeconds) {
			refreshHz_ = QueryRefreshRate();
			lastRefreshQuery_ = now;
		}

		if (settings_.vsync && settings_.snapToRefresh) {
			seconds = SnapToRefresh(seconds);
		}

		accumulator_ += seconds;

		const int maxUpdates = (std::max)(settings_.maxUpdatesPerFrame, 1);
		int updates = 0;
		while (accumulator_ >= kStepSeconds && updates < maxUpdates) {
			accumulator_ -= kStepSeconds;
			++updates;
		}

		// まだ1更新ぶん以上残っている＝上限まで回しても追いつけなかった。
		// **遅れは捨ててスローにします**（溜めておくと、重い場面の後に早送りになります）。
		// 戻す先は基準位置。1更新ぶんぎりぎりで持ち越すと、以後の小さな揺れを全部「遅れ」と数えます
		if (accumulator_ >= kStepSeconds) {
			accumulator_ = kStepSeconds * kAccumulatorPhase;
			++lateFrames_;
		}
		lastUpdates_ = updates;

		++statsFrames_;
		statsUpdates_ += updates;
		const double statsElapsed = ToSeconds(now - statsStart_);
		if (statsElapsed >= kStatsIntervalSeconds) {
			renderFps_ = static_cast<float>(statsFrames_ / statsElapsed);
			updatesPerSecond_ = static_cast<float>(statsUpdates_ / statsElapsed);
			statsFrames_ = 0;
			statsUpdates_ = 0;
			statsStart_ = now;
		}

		frameMsHistory_[historyOffset_] = static_cast<float>(lastFrameSeconds_ * 1000.0);
		historyOffset_ = (historyOffset_ + 1) % kHistorySize;

		DirectXCommon::GetInstance()->SetPresentSyncInterval(GetSyncInterval());

		return updates;
	}

	void FrameTimer::EndFrame() {
		const int cap = settings_.renderFpsCap;
		if (cap <= 0) {
			lastCap_ = 0;
			return;
		}

		const int64_t period = frequency_ / cap;
		const int64_t now = Now();

		if (cap != lastCap_) {
			lastCap_ = cap;
			nextCapTarget_ = now;
		}

		// 前回の目標から数える。今から数えると、描くのにかかった時間ぶん毎回遅れていきます
		nextCapTarget_ += period;

		if (nextCapTarget_ <= now) {
			// 目標をもう過ぎた（描くのに1周より長くかかった）。**待たずに進みます。**
			// 基準は今へ取り直す。過去の目標のままだと、遅れを取り返そうと待たずに何枚も続けて描きます
			nextCapTarget_ = now;
			return;
		}

		WaitUntil(nextCapTarget_);
	}

	uint32_t FrameTimer::GetSyncInterval() const {
		if (!settings_.vsync) {
			return 0;
		}
		return static_cast<uint32_t>(std::clamp(settings_.syncInterval, 1, 4));
	}

	int64_t FrameTimer::Now() const {
		LARGE_INTEGER counter{};
		QueryPerformanceCounter(&counter);
		return counter.QuadPart;
	}

	int FrameTimer::QueryRefreshRate() const {
		HWND hwnd = WinApp::GetInstance()->GetHwnd();
		if (hwnd == nullptr) {
			return 0;
		}

		HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
		MONITORINFOEXW info{};
		info.cbSize = sizeof(info);
		if (!GetMonitorInfoW(monitor, &info)) {
			return 0;
		}

		DEVMODEW mode{};
		mode.dmSize = sizeof(mode);
		if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
			return 0;
		}

		// 0と1は「ハードウェアの既定」で、実際の値ではありません
		return (mode.dmDisplayFrequency > 1) ? static_cast<int>(mode.dmDisplayFrequency) : 0;
	}

	double FrameTimer::SnapToRefresh(double seconds) const {
		if (refreshHz_ <= 0) {
			return seconds;
		}

		const double period = static_cast<double>(GetSyncInterval()) / static_cast<double>(refreshHz_);
		const double multiple = std::round(seconds / period);
		if (multiple < 1.0) {
			return seconds;
		}

		const double snapped = multiple * period;
		return (std::abs(seconds - snapped) <= kSnapToleranceSeconds) ? snapped : seconds;
	}

	void FrameTimer::WaitUntil(int64_t target) const {
		for (;;) {
			const int64_t now = Now();
			if (now >= target) {
				return;
			}

			const double remaining = ToSeconds(target - now);
			if (remaining <= kSpinSeconds) {
				YieldProcessor();
				continue;
			}

			const double sleepSeconds = remaining - kSpinSeconds;
			if (waitTimer_ != nullptr) {
				// 負の値は相対時間。単位は100ナノ秒
				LARGE_INTEGER due{};
				due.QuadPart = -static_cast<LONGLONG>(sleepSeconds * 10'000'000.0);
				SetWaitableTimerEx(waitTimer_, &due, 0, nullptr, nullptr, nullptr, 0);
				WaitForSingleObject(waitTimer_, INFINITE);
			} else {
				Sleep(static_cast<DWORD>(sleepSeconds * 1000.0));
			}
		}
	}

	void FrameTimer::DrawImGui() {
#ifdef USE_IMGUI
		// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
		ImGui::Begin("Frame");

		ImGui::Text("Render : %6.1f fps  (%.2f ms)", renderFps_, lastFrameSeconds_ * 1000.0);
		ImGui::Text("Update : %6.1f /s   (game speed %.0f%%)",
			updatesPerSecond_, updatesPerSecond_ / static_cast<float>(kFixedUpdateRate) * 100.0f);
		if (refreshHz_ > 0) {
			ImGui::Text("Monitor: %d Hz", refreshHz_);
		} else {
			ImGui::TextDisabled("Monitor: unknown");
		}
		ImGui::Text("Updates this frame: %d   Late frames: %d", lastUpdates_, lateFrames_);
		ImGui::SameLine();
		if (ImGui::SmallButton("Reset")) {
			lateFrames_ = 0;
		}
		ImGui::SetItemTooltip("Late frame = rendering fell behind and the game slowed down.");

		ImGui::PlotLines("##frameMs", frameMsHistory_.data(), static_cast<int>(kHistorySize),
			static_cast<int>(historyOffset_), "frame time (0-50 ms)", 0.0f, 50.0f, ImVec2(-1.0f, 60.0f));

		ImGui::SeparatorText("VSync");
		ImGui::Checkbox("VSync", &settings_.vsync);
		if (settings_.vsync) {
			ImGui::SliderInt("Sync interval", &settings_.syncInterval, 1, 4);
			ImGui::SetItemTooltip("Refreshes to wait per present. 2 on a 60 Hz monitor = 30 fps.");
			ImGui::Checkbox("Snap to refresh", &settings_.snapToRefresh);
			ImGui::SetItemTooltip(
				"Treat frame times near a multiple of the refresh period as exact.\n"
				"Prevents 0/2 update jitter on 60 Hz monitors.");
		} else {
			ImGui::TextDisabled(DirectXCommon::GetInstance()->IsTearingSupported()
				? "Tearing: supported (present does not wait)"
				: "Tearing: not supported (compositor may still cap)");
		}

		ImGui::SeparatorText("Render cap");
		static constexpr int kCapPresets[] = { 0, 30, 60, 120, 144, 240 };
		for (size_t i = 0; i < std::size(kCapPresets); ++i) {
			if (i > 0) {
				ImGui::SameLine();
			}
			const int preset = kCapPresets[i];
			const std::string label = (preset == 0) ? "Off" : std::to_string(preset);
			if (ImGui::RadioButton(label.c_str(), settings_.renderFpsCap == preset)) {
				settings_.renderFpsCap = preset;
			}
		}
		ImGui::DragInt("FPS cap (0 = off)", &settings_.renderFpsCap, 1.0f, 0, 1000);
		settings_.renderFpsCap = (std::max)(settings_.renderFpsCap, 0);

		ImGui::SeparatorText("Update");
		ImGui::SliderInt("Max updates / frame", &settings_.maxUpdatesPerFrame, 1, 4);
		ImGui::SetItemTooltip(
			"1: slow down when rendering drops below 60 fps.\n"
			"2+: catch up instead, but GPUParticle bursts can be lost\n"
			"(emitter constants are overwritten before the GPU reads them).");

		ImGui::End();
#endif
	}
}
