#include "WinApp.h"
#ifdef USE_IMGUI
#include "externals/imgui/imgui_impl_win32.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

namespace EwanEngine {
	WinApp* WinApp::GetInstance() {
		static WinApp instance;
		return &instance;
	}

	LRESULT CALLBACK WinApp::WindowProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
#ifdef USE_IMGUI
		if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
#endif
		switch (msg) {
		case WM_DESTROY:
			PostQuitMessage(0);
			return 0;

		case WM_SIZE:
		{
			// 最小化は無視、有効なサイズのみ記録
			if (wParam != SIZE_MINIMIZED) {
				UINT w = LOWORD(lParam);
				UINT h = HIWORD(lParam);
				if (w > 0 && h > 0) {
					WinApp* self = WinApp::GetInstance();
					self->pendingWidth_ = static_cast<int32_t>(w);
					self->pendingHeight_ = static_cast<int32_t>(h);
					self->isSizeDirty_ = true;
				}
			}
			break;
		}
		}
		return DefWindowProc(hWnd, msg, wParam, lParam);
	}

	void WinApp::Initialize(const wchar_t* title, int32_t width, int32_t height) {
		wc_.lpfnWndProc = WindowProc;
		wc_.lpszClassName = L"CG2WindowClass";
		wc_.hInstance = GetModuleHandle(nullptr);
		wc_.hCursor = LoadCursor(nullptr, IDC_ARROW);
		RegisterClass(&wc_);

		RECT wrc = { 0, 0, width, height };
		AdjustWindowRect(&wrc, WS_OVERLAPPEDWINDOW, false);

		hWnd_ = CreateWindow(
			wc_.lpszClassName, title, WS_OVERLAPPEDWINDOW,
			CW_USEDEFAULT, CW_USEDEFAULT, wrc.right - wrc.left, wrc.bottom - wrc.top,
			nullptr, nullptr, wc_.hInstance, nullptr);

		ShowWindow(hWnd_, SW_SHOW);
	}

	void WinApp::ToggleFullscreen() {
		isFullscreen_ = !isFullscreen_;

		if (isFullscreen_) {
			// ---- ウィンドウモード → ボーダーレスフルスクリーン ----

			// 現在のウィンドウスタイルと位置を保存
			savedStyle_ = GetWindowLong(hWnd_, GWL_STYLE);
			GetWindowRect(hWnd_, &savedRect_);

			// 最も近いモニターの解像度を取得
			HMONITOR hMonitor = MonitorFromWindow(hWnd_, MONITOR_DEFAULTTONEAREST);
			MONITORINFO mi = { sizeof(mi) };
			GetMonitorInfo(hMonitor, &mi);

			// 枠なしウィンドウ(WS_POPUP)でモニター全体を覆う
			SetWindowLong(hWnd_, GWL_STYLE, WS_POPUP);
			SetWindowPos(
				hWnd_, HWND_TOP,
				mi.rcMonitor.left, mi.rcMonitor.top,
				mi.rcMonitor.right - mi.rcMonitor.left,
				mi.rcMonitor.bottom - mi.rcMonitor.top,
				SWP_FRAMECHANGED | SWP_NOACTIVATE);
			ShowWindow(hWnd_, SW_MAXIMIZE);
		} else {
			// ---- ボーダーレスフルスクリーン → ウィンドウモード ----

			// 保存しておいたスタイルと位置を復元
			SetWindowLong(hWnd_, GWL_STYLE, savedStyle_);
			SetWindowPos(
				hWnd_, nullptr,
				savedRect_.left, savedRect_.top,
				savedRect_.right - savedRect_.left,
				savedRect_.bottom - savedRect_.top,
				SWP_FRAMECHANGED | SWP_NOACTIVATE);
			ShowWindow(hWnd_, SW_NORMAL);
		}
	}

	bool WinApp::ProcessMessage() {
		MSG msg{};
		while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);

			if (msg.message == WM_QUIT) {
				return false;
			}
		}
		return true;
	}

	void WinApp::Finalize() {
		CloseWindow(hWnd_);
		UnregisterClass(wc_.lpszClassName, wc_.hInstance);
	}
}