#pragma once
#include <Windows.h>
#include <cstdint>

namespace EwanEngine {
	class WinApp {
	public:
		// 静的なインスタンス取得
		static WinApp* GetInstance();

		// ウィンドウ生成
		void Initialize(const wchar_t* title, int32_t width, int32_t height);
		// メッセージの処理（ループの継続判定）
		bool ProcessMessage();
		// 終了処理
		void Finalize();

		// フルスクリーン切り替え（ボーダーレス方式）
		void ToggleFullscreen();
		bool IsFullscreen() const { return isFullscreen_; }

		// リサイズ検知（メインループから毎フレーム呼ぶ）
		bool IsSizeDirty() const { return isSizeDirty_; }
		int32_t GetPendingWidth()  const { return pendingWidth_; }
		int32_t GetPendingHeight() const { return pendingHeight_; }
		void    ClearSizeDirty() { isSizeDirty_ = false; }

		// getter
		HWND      GetHwnd()      const { return hWnd_; }
		HINSTANCE GetHinstance() const { return wc_.hInstance; }

		static const int kWindowWidth = 1280; // 横幅
		static const int kWindowHeight = 720;  // 縦幅

	private:
		WinApp() = default;
		~WinApp() = default;
		WinApp(const WinApp&) = delete;
		WinApp& operator=(const WinApp&) = delete;

		// ウィンドウプロシージャ（静的関数として定義）
		static LRESULT CALLBACK WindowProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

	private:
		HWND      hWnd_ = nullptr;
		WNDCLASS  wc_{};

		// フルスクリーン管理
		bool isFullscreen_ = false;
		RECT savedRect_{};           // ウィンドウモード時の位置・サイズ保存用
		LONG savedStyle_ = 0;        // ウィンドウスタイル保存用

		// WM_SIZE 検知 → メインループで ResizeBuffers を呼ぶための中継
		bool    isSizeDirty_ = false;
		int32_t pendingWidth_ = 0;
		int32_t pendingHeight_ = 0;
	};
}