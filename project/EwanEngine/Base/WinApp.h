#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <Windows.h>

namespace EwanEngine {

	/// <summary>
	/// WindowsAPIを用いたウィンドウの生成、OSメッセージループの処理、および
	/// フルスクリーン・リサイズイベントなどのウィンドウ状態変更を制御するプラットフォーム管理クラス。
	/// </summary>
	class WinApp {
	public:
		// --- 初期化・毎フレーム・終了 ---
		/// <summary>
		/// WinApp の唯一のインスタンスを取得します（シングルトンパターン）。
		/// </summary>
		/// <returns>WinApp のインスタンスポインタ</returns>
		static WinApp* GetInstance();

		/// <summary>
		/// ウィンドウクラスの登録、クライアント領域に応じたウィンドウサイズの調整、およびHWNDの生成を行い、画面に表示します。
		/// </summary>
		/// <param name="title">ウィンドウのタイトルバーに表示される文字列</param>
		/// <param name="width">生成するクライアント領域（描画画面）の横幅</param>
		/// <param name="height">生成するクライアント領域（描画画面）の縦幅</param>
		/// <param name="maximized">最大化して出す（右上の四角を押した状態。描く大きさはその後の WM_SIZE で合わせる）</param>
		void Initialize(const wchar_t* title, int32_t width, int32_t height, bool maximized = false);

		/// <summary>
		/// Windows OS から送られてくるメッセージ（キー入力や終了要求など）をキューから抽出し、適切にディスパッチします。
		/// </summary>
		/// <returns>アプリケーションを継続する場合は true、WM_QUIT を検知して終了する場合は false</returns>
		bool ProcessMessage();

		/// <summary>
		/// 開いているウィンドウをクローズし、初期化時に登録したウィンドウクラスをOSから登録解除します。
		/// </summary>
		void Finalize();

		// --- フルスクリーン・カーソル ---
		/// <summary>
		/// 通常のウィンドウモードと、枠なしのボーダーレスフルスクリーンモードを相互に切り替えます。
		/// 切り替え時は元のスタイルや位置が安全に退避・復元されます。
		/// </summary>
		void ToggleFullscreen();

		/// <summary>現在の画面がフルスクリーン状態かどうかを取得します。</summary>
		bool IsFullscreen() const { return isFullscreen_; }

		/// <summary>
		/// 画面の上でマウスカーソルを出すかどうかを切り替えます。
		/// </summary>
		/// <param name="visible">false でクライアント領域の上だけカーソルが消えます</param>
		/// <remarks>
		/// **消えるのはウィンドウの中だけ**です。枠やタイトルバーの上、
		/// 他のウィンドウの上では今までどおり出ます（リサイズできなくなると困るため）。
		///
		/// `ShowCursor` は「見せろ／隠せ」を数え上げる作りで、
		/// 増減の釣り合いが崩れると戻せなくなります。ここでは `WM_SETCURSOR` を
		/// 掴んで毎回決め直しているので、何度呼んでも壊れません。
		/// </remarks>
		void SetCursorVisible(bool visible);

		// --- 大きさの変更 ---
		/// <summary>
		/// OS側（WM_SIZE）で解像度の変更が発生したかどうかを判定するフラグを取得します。
		/// メインループ側でこのフラグを監視し、true であれば GraphicsDevice::ResizeBuffers を呼び出します。
		/// </summary>
		bool IsSizeDirty() const { return isSizeDirty_; }

		/// <summary>OSから通知された、リサイズ完了後の最新の画面横幅を取得します。</summary>
		int32_t GetPendingWidth()  const { return pendingWidth_; }

		/// <summary>OSから通知された、リサイズ完了後の最新の画面縦幅を取得します。</summary>
		int32_t GetPendingHeight() const { return pendingHeight_; }

		/// <summary>
		/// リサイズ処理の反映が完了したことをエンジンに通知し、リサイズ汚染フラグをクリアします。
		/// </summary>
		void    ClearSizeDirty() { isSizeDirty_ = false; }

		// --- 落とされたファイル ---
		/// <summary>エクスプローラーからウィンドウへ落とされたファイル1回ぶん</summary>
		struct DroppedFiles {
			/// <summary>ファイルのパス（UTF-8）</summary>
			std::vector<std::string> paths;
			/// <summary>落とした場所（クライアント領域の座標）</summary>
			int32_t x = 0;
			int32_t y = 0;
		};

		/// <summary>
		/// 落とされたファイルを受け取って空にします（エディタの Assets が毎フレーム呼ぶ）。
		/// ファイルを受け付けるのは ImGui のある構成（Debug）だけ
		/// </summary>
		std::vector<DroppedFiles> TakeDroppedFiles() { return std::move(droppedFiles_); }

		// --- 取得 ---
		// 各種OSハンドルラッパーGetter
		HWND      GetHwnd()      const { return hWnd_; }
		HINSTANCE GetHinstance() const { return wc_.hInstance; }

		// 標準解像度定数
		static const int kWindowWidth = 1920;  // 標準横幅
		static const int kWindowHeight = 1080;  // 標準縦幅

	private:
		// --- シングルトン ---
		// シングルトン運用のための隠蔽
		WinApp() = default;
		~WinApp() = default;
		WinApp(const WinApp&) = delete;
		WinApp& operator=(const WinApp&) = delete;

		/// <summary>
		/// Windowsから送信される各種メッセージ（破棄命令・サイズ変更等）をフックして処理する静的コールバック関数。
		/// </summary>
		static LRESULT CALLBACK WindowProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

	private:
		// --- 持っている物 ---
		HWND      hWnd_ = nullptr;
		WNDCLASS  wc_{};

		// フルスクリーン制御用パラメータ
		bool isFullscreen_ = false;
		RECT savedRect_{};           // ウィンドウモード時の配置矩形退避用
		LONG savedStyle_ = 0;        // ウィンドウモード時のスタイル割当退避用

		/// <summary>ウィンドウの中でカーソルを出すか。`WM_SETCURSOR` がこれを見ます</summary>
		bool isCursorVisible_ = true;

		// WM_SIZE メッセージによるリサイズ中継用バッファ
		bool    isSizeDirty_ = false;
		int32_t pendingWidth_ = 0;
		int32_t pendingHeight_ = 0;

		/// <summary>WM_DROPFILES で受けた物（TakeDroppedFiles まで貯める）</summary>
		std::vector<DroppedFiles> droppedFiles_;
	};
}