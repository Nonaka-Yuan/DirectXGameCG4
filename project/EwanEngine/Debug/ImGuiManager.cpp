#include "ImGuiManager.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "externals/imgui/imgui_internal.h"

#include "Base/WinApp.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Debug/EditorPanels.h"

namespace EwanEngine {

#ifdef USE_IMGUI
	namespace {
		// ImGuiバックエンドのコールバックは素の関数ポインタなので、
		// SRVヒープの割り当て状態はここ（無名名前空間）で保持する。
		GraphicsDevice* g_srvAllocDevice = nullptr;
		bool g_srvSlot0Used = false;              // ヒープ先頭(0番)はImGui用の予約枠
		std::vector<uint32_t> g_srvFreeIndices;   // 解放されたスロットの再利用プール

		//=============================================================================
		// ImGui の SRV の枠（バックエンドから呼ばれる）
		//=============================================================================


		// ===== CPU ハンドルから枠の番号を出す =====
		// CPUハンドルからSRVヒープのインデックスを逆算する
		uint32_t SrvIndexFromCPUHandle(D3D12_CPU_DESCRIPTOR_HANDLE handle) {
			const SIZE_T start = g_srvAllocDevice->GetSrvCPUHandle(0).ptr;
			const UINT stride = g_srvAllocDevice->GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
			return static_cast<uint32_t>((handle.ptr - start) / stride);
		}

		// ===== 枠を借りる =====
		// ImGuiがテクスチャ（フォントアトラス等）を作る際に呼ぶディスクリプタ確保処理
		void ImGuiSrvDescriptorAlloc(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle) {
			uint32_t index = 0;
			if (!g_srvSlot0Used) {
				index = 0;
				g_srvSlot0Used = true;
			} else if (!g_srvFreeIndices.empty()) {
				index = g_srvFreeIndices.back();
				g_srvFreeIndices.pop_back();
			} else {
				index = g_srvAllocDevice->AllocateSrvIndex();
			}
			*outCpuHandle = g_srvAllocDevice->GetSrvCPUHandle(index);
			*outGpuHandle = g_srvAllocDevice->GetSrvGPUHandle(index);
		}

		// ===== 枠を返す =====
		// ImGuiがテクスチャを破棄する際に呼ぶディスクリプタ解放処理
		void ImGuiSrvDescriptorFree(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE) {
			const uint32_t index = SrvIndexFromCPUHandle(cpuHandle);
			if (index == 0) {
				g_srvSlot0Used = false;
			} else {
				g_srvFreeIndices.push_back(index);
			}
		}
	}
#endif

#ifdef USE_IMGUI
	namespace {
		/// <summary>エディタの文字の大きさ。imgui.ini の [EwanEditor][Settings] に書く（ImGui の窓の並びと同じファイル）</summary>
		float g_fontSize = 16.0f;

		//=============================================================================
		// imgui.ini の読み書き（[EwanEditor][Settings]）
		//=============================================================================


		// ===== 節の始まりを読む =====
		void* SettingsReadOpen(ImGuiContext*, ImGuiSettingsHandler*, const char* name) {
			return std::strcmp(name, "Settings") == 0 ? reinterpret_cast<void*>(1) : nullptr;
		}

		// ===== 1行（FontSize=）を読む =====
		void SettingsReadLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
			float size = 0.0f;
			if (sscanf_s(line, "FontSize=%f", &size) == 1) { ImGuiManager::SetFontSize(size); }
		}

		// ===== 文字の大きさを書く =====
		void SettingsWriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
			out->appendf("[%s][Settings]\nFontSize=%g\n\n", handler->TypeName, g_fontSize);
		}
	}
#endif

	//=============================================================================
	// 文字の大きさ
	//=============================================================================


	// ===== 文字の大きさを返す =====
	float ImGuiManager::GetFontSize() {
#ifdef USE_IMGUI
		return g_fontSize;
#else
		return 16.0f;
#endif
	}

	// ===== 文字の大きさを変える =====
	void ImGuiManager::SetFontSize(float size) {
#ifdef USE_IMGUI
		g_fontSize = (std::clamp)(size, kMinFontSize, kMaxFontSize);
		if (ImGui::GetCurrentContext()) {
			// 1.92 のフォントは大きさを変えると、その大きさの字をその場で作る（作り直しの手間は要らない）
			ImGui::GetStyle().FontSizeBase = g_fontSize;
			ImGui::MarkIniSettingsDirty();
		}
#else
		(void)size;
#endif
	}

	//=============================================================================
	// 初期化
	//=============================================================================


	// ===== インスタンスの取得 =====
	ImGuiManager* ImGuiManager::GetInstance() {
		static ImGuiManager instance;
		return &instance;
	}

	// ===== 初期化 =====
	void ImGuiManager::Initialize() {
#ifdef USE_IMGUI
		// エンジンの最新インスタンスへの参照をローカルキャッシュに同期
		graphicsDevice_ = GraphicsDevice::GetInstance();

		// --- コンテキストとバックエンド ---
		// 1. ImGuiコンテキストの作成とバージョンチェック
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();

		// 2. スタイルの設定（視認性の高いダークテーマを採用）
		ImGui::StyleColorsDark();

		// 3. Win32プラットフォーム用バックエンドの初期化（ウィンドウハンドルの紐付け）
		ImGui_ImplWin32_Init(WinApp::GetInstance()->GetHwnd());

		// 4. DirectX12用バックエンドの初期化
		// ※旧シグネチャの ImGui_ImplDX12_Init() はフォント転送用に「別のコマンドキュー」を内部生成してしまい、
		//   フォントテクスチャの COPY_DEST → PIXEL_SHADER_RESOURCE 遷移が描画キューとは別キュー上で行われる。
		//   その結果、描画キュー側から見るとテクスチャが COPY_DEST のままとなり、GPUベースバリデーションが
		//   GPU_BASED_VALIDATION_INCOMPATIBLE_TEXTURE_LAYOUT を不定期に報告する。
		//   これを避けるため InitInfo 版を使い、エンジン本体のコマンドキューを明示的に渡す。
		// ※ヒープの先頭(0番スロット)はImGuiのフォント用予約枠。動的フォントアトラスが追加テクスチャを
		//   要求した場合はコールバック経由でエンジンのSRVアロケータから確保する。
		g_srvAllocDevice = graphicsDevice_;

		ImGui_ImplDX12_InitInfo initInfo{};
		initInfo.Device = graphicsDevice_->GetDevice().Get();
		initInfo.CommandQueue = graphicsDevice_->GetCommandQueue().Get();  // 描画と同一のキューでテクスチャ転送を行う
		initInfo.NumFramesInFlight = 2;                              // ダブルバッファリング構成
		initInfo.RTVFormat = kDisplayFormat;                         // バックバッファの形式に一致
		initInfo.DSVFormat = DXGI_FORMAT_UNKNOWN;                    // 画面へ写すときは深度を使わない（PreDraw）
		initInfo.SrvDescriptorHeap = graphicsDevice_->GetSrvHeap();        // エンジン側で一括管理しているメインSRVヒープ
		initInfo.SrvDescriptorAllocFn = ImGuiSrvDescriptorAlloc;
		initInfo.SrvDescriptorFreeFn = ImGuiSrvDescriptorFree;
		ImGui_ImplDX12_Init(&initInfo);

		// --- フォントと設定 ---
		// 5. フォント設定
		// ※1.92以降のバックエンド（RendererHasTextures対応）ではアトラスは動的に構築されるため、
		//   ここで Fonts->Build() を呼ぶ必要はない。
		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

		// 日本語を出すため、エディタの字は全部 Noto Sans JP（ゲームの UI と同じ）。
		// 1.92 は使った字だけをその場で読み込むので、日本語の字を全部あらかじめ積まなくてよい（字の範囲も指定しない）
		const std::string fontPath = EngineAsset("resources/fonts/NotoSansJP-VF.ttf");
		std::error_code ec;
		if (std::filesystem::exists(std::filesystem::path(std::u8string(fontPath.begin(), fontPath.end())), ec)) {
			ImFontConfig config;
			config.OversampleH = 2;
			// 細い線の字が薄く見えないよう、少し濃く
			config.RasterizerMultiply = 1.25f;
			if (!io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 0.0f, &config)) { Log("[ImGui] cannot read " + fontPath + "; using the built-in font\n"); }
		} else {
			Log("[ImGui] font not found: " + fontPath + "; using the built-in font (no Japanese)\n");
		}
		// 文字の大きさは imgui.ini に覚える（最初の NewFrame で ini を読むので、その前に読み手を足す）
		ImGuiSettingsHandler handler;
		handler.TypeName = "EwanEditor";
		handler.TypeHash = ImHashStr("EwanEditor");
		handler.ReadOpenFn = SettingsReadOpen;
		handler.ReadLineFn = SettingsReadLine;
		handler.WriteAllFn = SettingsWriteAll;
		ImGui::AddSettingsHandler(&handler);
		// パネルを開いているかも同じファイルに（[EwanPanels][Open]）
		EditorPanels::InstallSettingsHandler();
		ImGui::GetStyle().FontSizeBase = g_fontSize;
#endif
	}

	//=============================================================================
	// 毎フレーム
	//=============================================================================


	// ===== フレームを始める =====
	// フレーム開始処理
	void ImGuiManager::Begin() {
#ifdef USE_IMGUI
		// 各種バックエンドへ新フレームの開始を通知し、内部タイマーやマウス座標を更新
		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
#endif
	}

	// ===== フレームを終える =====
	// UI受付の終了とジオメトリ構築
	void ImGuiManager::End() {
#ifdef USE_IMGUI
		// 画面上に構築された各種ウィンドウ、スライダー等の配置データから、描画用の頂点バッファデータを内部生成
		ImGui::Render();
#endif
	}

	// ===== 描画の命令を積む =====
	// コマンドリストへの描画命令の記録
	void ImGuiManager::Draw() {
#ifdef USE_IMGUI
		// エンジンの最新コマンドリストを取得し、ImGuiのレンダリングコマンドを書き込む
		// ※必ず事前に対象のレンダーターゲットがセットされ、OMSetRenderTargets が有効な状態で呼び出すこと
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), graphicsDevice_->GetCommandList());
#endif
	}

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== 終了 =====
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
		graphicsDevice_ = nullptr;

		// SRVスロット管理状態のリセット
		g_srvAllocDevice = nullptr;
		g_srvSlot0Used = false;
		g_srvFreeIndices.clear();
#endif
	}
} // namespace EwanEngine