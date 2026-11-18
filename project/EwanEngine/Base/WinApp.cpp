#include "WinApp.h"

#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#ifdef USE_IMGUI
#include "externals/imgui/imgui_impl_win32.h"
// ImGuiのWindowsメッセージハンドラ（外部前方宣言）
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

namespace EwanEngine {

	//=============================================================================
	// インスタンス
	//=============================================================================


	// ===== インスタンスの取得 =====
	// インスタンスの取得（静的ローカル変数によるスレッドセーフなシングルトン）
	WinApp* WinApp::GetInstance() {
		static WinApp instance;
		return &instance;
	}

	//=============================================================================
	// OS のメッセージ
	//=============================================================================


	// ===== ウィンドウへのメッセージを受ける =====
	// ウィンドウプロシージャの実体
	LRESULT CALLBACK WinApp::WindowProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
#ifdef USE_IMGUI
		// ImGuiのUI操作メッセージが走っている場合は、OS側の通常プロシージャ処理をバイパスする
		if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
#endif
		switch (msg) {
		// --- カーソルの見た目 ---
		case WM_SETCURSOR:
			// **カーソルの見た目はここでしか止められません。** ウィンドウの上へ来るたび、
			// OSがクラスに登録された矢印へ戻そうとします（`ShowCursor` の数え上げは
			// 増減の釣り合いが崩れると戻せなくなるので使っていません）。
			//
			// 判定するのはクライアント領域の中だけ。枠やタイトルバーの上では
			// リサイズの矢印を出したいので、そこは既定へ委ねます
			if (LOWORD(lParam) == HTCLIENT && !WinApp::GetInstance()->isCursorVisible_) {
				SetCursor(nullptr);
				return TRUE;
			}
			break;

		// --- ファイルが落とされた ---
		case WM_DROPFILES:
		{
			// エクスプローラーから落とされたファイル。パスは UTF-8 にして貯めておき、エディタの Assets が取りに来る
			HDROP drop = reinterpret_cast<HDROP>(wParam);
			WinApp::DroppedFiles files;
			POINT point{};
			DragQueryPoint(drop, &point);
			files.x = point.x;
			files.y = point.y;
			const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
			for (UINT i = 0; i < count; ++i) {
				std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
				DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size() + 1));
				const int bytes = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), nullptr, 0, nullptr, nullptr);
				std::string utf8(static_cast<size_t>(bytes), '\0');
				WideCharToMultiByte(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), utf8.data(), bytes, nullptr, nullptr);
				files.paths.push_back(std::move(utf8));
			}
			DragFinish(drop);
			WinApp::GetInstance()->droppedFiles_.push_back(std::move(files));
			return 0;
		}

		// --- ウィンドウが閉じた ---
		case WM_DESTROY:
			// メッセージループを正常終了させるため、OSに終了コード0を送信
			PostQuitMessage(0);
			return 0;

		// --- 大きさが変わった ---
		case WM_SIZE:
		{
			// ウィンドウの最小化操作による「サイズ0」の誤検知を防ぎ、有効なリサイズのみをフック
			if (wParam != SIZE_MINIMIZED) {
				UINT w = LOWORD(lParam); // LPARAMの下位16ビットから横幅を取得
				UINT h = HIWORD(lParam); // LPARAMの上位16ビットから縦幅を取得
				if (w > 0 && h > 0) {
					WinApp* self = WinApp::GetInstance();
					self->pendingWidth_ = static_cast<int32_t>(w);
					self->pendingHeight_ = static_cast<int32_t>(h);
					self->isSizeDirty_ = true; // メインループにリサイズ要求が来たことを通知
				}
			}
			break;
		}
		}
		// 自身のスイッチケースで処理しなかったその他の汎用OSメッセージは既定のハンドラへ委ねる
		return DefWindowProc(hWnd, msg, wParam, lParam);
	}

	//=============================================================================
	// 初期化
	//=============================================================================


	// ===== ウィンドウを作って出す =====
	// 初期化とウィンドウアロケーション
	void WinApp::Initialize(const wchar_t* title, int32_t width, int32_t height, bool maximized) {
		// 1. ウィンドウクラスの設定とOSへの登録
		wc_.lpfnWndProc = WindowProc;
		wc_.lpszClassName = L"CG2WindowClass";
		wc_.hInstance = GetModuleHandle(nullptr);
		wc_.hCursor = LoadCursor(nullptr, IDC_ARROW); // 標準の矢印カーソルをロード
		RegisterClass(&wc_);

		// 2. 指定された解像度が「タイトルバーや外枠を含まない純粋な描画領域」となるよう矩形を自動補正
		RECT wrc = { 0, 0, width, height };
		AdjustWindowRect(&wrc, WS_OVERLAPPEDWINDOW, false);

		// 3. ウィンドウインスタンスの生成
		hWnd_ = CreateWindow(
			wc_.lpszClassName, title, WS_OVERLAPPEDWINDOW,
			CW_USEDEFAULT, CW_USEDEFAULT, // 生成時の初期配置座標（OSの自動規定値）
			wrc.right - wrc.left, wrc.bottom - wrc.top, // 補正後の外枠を含む全体サイズ
			nullptr, nullptr, wc_.hInstance, nullptr);

#ifdef USE_IMGUI
		// エディタの Assets へファイルを落として取り込めるように（エディタの無い構成では受けない）
		DragAcceptFiles(hWnd_, TRUE);
#endif

		// 画面上にウィンドウを表示（最大化なら、元に戻したときの大きさは width x height のまま）
		ShowWindow(hWnd_, maximized ? SW_MAXIMIZE : SW_SHOW);
	}

	//=============================================================================
	// ウィンドウの状態
	//=============================================================================


	// ===== カーソルを出す・消す =====
	void WinApp::SetCursorVisible(bool visible) {
		isCursorVisible_ = visible;

		// 既にカーソルがウィンドウの中にあると、動かすまで WM_SETCURSOR が来ません。
		// その場で消して、切り替えた瞬間から効くようにします。
		//
		// **戻すときは何もしません。** ここで矢印を差し込むと、ImGuiが選んだ形
		// （パネルの縁のリサイズ矢印など）を毎フレーム上書きしてしまいます。
		// 次に動かした時点で WM_SETCURSOR が来て、そちらが決め直します
		if (!visible && hWnd_ != nullptr && hWnd_ == GetForegroundWindow()) {
			POINT point{};
			RECT client{};
			if (GetCursorPos(&point) && ScreenToClient(hWnd_, &point) && GetClientRect(hWnd_, &client)
				&& PtInRect(&client, point)) {
				SetCursor(nullptr);
			}
		}
	}

	// ===== フルスクリーンを切り替える =====
	// ボーダーレスフルスクリーンとウィンドウモードの動的トグル切り替え
	void WinApp::ToggleFullscreen() {
		isFullscreen_ = !isFullscreen_;

		if (isFullscreen_) {
			// --- ウィンドウモード → ボーダーレスフルスクリーンへの移行 ---
			// 復帰できるように、現在のウィンドウスタイル（枠線の有無など）と座標情報を退避
			savedStyle_ = GetWindowLong(hWnd_, GWL_STYLE);
			GetWindowRect(hWnd_, &savedRect_);

			// ウィンドウが現在最も多く重なっているモニターのハードウェア情報を捕捉
			HMONITOR hMonitor = MonitorFromWindow(hWnd_, MONITOR_DEFAULTTONEAREST);
			MONITORINFO mi = { sizeof(mi) };
			GetMonitorInfo(hMonitor, &mi);

			// スタイルから全ての枠線・タイトルバー（WS_CAPTION / WS_THICKFRAME等）を排除した「WS_POPUP」へ書き換え
			SetWindowLong(hWnd_, GWL_STYLE, WS_POPUP);

			// 対象モニターの全画面解像度(rcMonitor)にピッタリ合わせて位置とサイズをリサイズ更新
			SetWindowPos(
				hWnd_, HWND_TOP,
				mi.rcMonitor.left, mi.rcMonitor.top,
				mi.rcMonitor.right - mi.rcMonitor.left,
				mi.rcMonitor.bottom - mi.rcMonitor.top,
				SWP_FRAMECHANGED | SWP_NOACTIVATE);

			// 最大化状態として強制表示
			ShowWindow(hWnd_, SW_MAXIMIZE);
		} else {
			// --- ボーダーレスフルスクリーン → ウィンドウモードへの復元 ---
			// 保存しておいた元の通常ウィンドウスタイルを再設定
			SetWindowLong(hWnd_, GWL_STYLE, savedStyle_);

			// 退避していた元の配置座標・ウィンドウサイズへ配置転換
			SetWindowPos(
				hWnd_, nullptr,
				savedRect_.left, savedRect_.top,
				savedRect_.right - savedRect_.left,
				savedRect_.bottom - savedRect_.top,
				SWP_FRAMECHANGED | SWP_NOACTIVATE);

			// 通常サイズ状態として復元表示
			ShowWindow(hWnd_, SW_NORMAL);
		}
	}

	//=============================================================================
	// 毎フレーム・終了
	//=============================================================================


	// ===== たまったメッセージを処理する =====
	// メッセージループ処理（毎フレーム呼び出し）
	bool WinApp::ProcessMessage() {
		MSG msg{};
		// キューにあるメッセージをすべて空になるまで一括処理（ノンブロッキング）
		while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg); // 仮想キーメッセージを文字メッセージに変換中継
			DispatchMessage(&msg);  // ウィンドウプロシージャ（WindowProc）へ伝達

			// OSからアプリケーションの強制終了命令が届いた場合、ループを抜けるサインを送る
			if (msg.message == WM_QUIT) {
				return false;
			}
		}
		return true;
	}

	// ===== 後始末 =====
	void WinApp::Finalize() {
		// ウィンドウの破棄
		CloseWindow(hWnd_);
		// クラス登録をOSから抹消し、メモリ資源のリークを防止
		UnregisterClass(wc_.lpszClassName, wc_.hInstance);
	}
} // namespace EwanEngine