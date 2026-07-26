#include "ImGuiManager.h"
#include "Base/WinApp.h"

namespace EwanEngine {

	// インスタンスの取得
	ImGuiManager* ImGuiManager::GetInstance() {
		static ImGuiManager instance;
		return &instance;
	}

	// 初期化
	void ImGuiManager::Initialize() {
#ifdef USE_IMGUI
		// エンジンの最新インスタンスへの参照をローカルキャッシュに同期
		dxCommon_ = DirectXCommon::GetInstance();

		// 1. ImGuiコンテキストの作成とバージョンチェック
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();

		// 2. スタイルの設定（視認性の高いダークテーマを採用）
		ImGui::StyleColorsDark();

		// 3. Win32プラットフォーム用バックエンドの初期化（ウィンドウハンドルの紐付け）
		ImGui_ImplWin32_Init(WinApp::GetInstance()->GetHwnd());

		// 4. DirectX12用バックエンドの初期化
		// ※動的リサイズ等でデバイスやSRVヒープの整合性を維持するため、最新の共通基盤から各種ハンドルを取得。
		// ※現在はヒープの先頭(0番スロット)をImGuiのフォント・内部テクスチャ用として割り当て。
		ImGui_ImplDX12_Init(
			dxCommon_->GetDevice().Get(),
			2,                                   // ダブルバッファリング構成
			DXGI_FORMAT_R8G8B8A8_UNORM,          // バックバッファのレンダーターゲット形式に一致
			dxCommon_->GetSrvHeap(),             // エンジン側で一括管理しているメインSRVヒープ
			dxCommon_->GetSrvCPUHandle(0),       // ImGui用フォントアロケート用CPUハンドル
			dxCommon_->GetSrvGPUHandle(0)        // ImGui用フォントアロケート用GPUハンドル
		);

		// 5. フォントテクスチャのビルド
		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		io.Fonts->Build();
#endif
	}

	// フレーム開始処理
	void ImGuiManager::Begin() {
#ifdef USE_IMGUI
		// 各種バックエンドへ新フレームの開始を通知し、内部タイマーやマウス座標を更新
		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
#endif
	}

	// UI受付の終了とジオメトリ構築
	void ImGuiManager::End() {
#ifdef USE_IMGUI
		// 画面上に構築された各種ウィンドウ、スライダー等の配置データから、描画用の頂点バッファデータを内部生成
		ImGui::Render();
#endif
	}

	// コマンドリストへの描画命令の記録
	void ImGuiManager::Draw() {
#ifdef USE_IMGUI
		// エンジンの最新コマンドリストを取得し、ImGuiのレンダリングコマンドを書き込む
		// ※必ず事前に対象のレンダーターゲットがセットされ、OMSetRenderTargets が有効な状態で呼び出すこと
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), dxCommon_->GetCommandList());
#endif
	}

	// 後始末とリソース解放
	void ImGuiManager::Finalize() {
#ifdef USE_IMGUI
		// バックエンドの安全なシャットダウン
		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();

		// コンテキストの破棄
		ImGui::DestroyContext();

		// メンバ資源のクリア
		srvHeap_.Reset();
		dxCommon_ = nullptr;
#endif
	}
} // namespace EwanEngine