#include "DirectXCommon.h"

#include <filesystem>
#include <cstring>
#include <cstdio>
#include <cassert>
#include <format>

#include "externals/DirectXTex/DirectXTex.h"

#include "Base/GpuCheck.h"
#include "Base/WinApp.h"
#include "Base/Logger.h"

namespace EwanEngine {
	std::unique_ptr<DirectXCommon> DirectXCommon::instance;

	//=============================================================================
	// 初期化
	//=============================================================================


	// ===== インスタンスの取得 =====
	DirectXCommon* DirectXCommon::GetInstance() {
		if (instance == nullptr) {
			instance = std::make_unique<DirectXCommon>(ConstructionKey{});
		}
		return instance.get();
	}

	// ===== 初期化 =====
	void DirectXCommon::Initialize(int32_t width, int32_t height) {
		width_ = width;
		height_ = height;

		// --- デバイス・コマンド・画面を作る ---
		// サブシステムをトポロジー順に初期化
		InitializeDXGIDevice();
		InitializeCommand();
		InitializeSwapChain();
		InitializeRenderTargets();
		InitializeDepthStencil();
		InitializeFence();
		// 毎フレーム変わる定数の置き場所（フレームごとに 4MB。足りなければその枠だけ増える）
		uploadRing_.Initialize(device_.Get(), kFramesInFlight, 4 * 1024 * 1024);

		// --- ビューポートとシザー ---
		// 標準ビューポートの設定
		viewport_.Width = (FLOAT)width_;
		viewport_.Height = (FLOAT)height_;
		viewport_.TopLeftX = 0;
		viewport_.TopLeftY = 0;
		viewport_.MinDepth = 0.0f;
		viewport_.MaxDepth = 1.0f;

		// 標準シザー矩形の設定（ビューポート全面をカバー）
		scissorRect_.left = 0;
		scissorRect_.right = width_;
		scissorRect_.top = 0;
		scissorRect_.bottom = height_;

		// --- SRV のヒープ ---
		// 1. 各種テクスチャやバッファを登録するための共通SRV用デスクリプタヒープの生成
		D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc = {};
		srvHeapDesc.NumDescriptors = kMaxSrvCount; // 最大管理枠。AllocateSrvIndex の上限判定と共有する
		srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; // パイプラインバインド可能にするフラグ

		HRESULT hr = device_->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&srvDescriptorHeap));
		EW_CHECK_HR(hr);

		// 2. プラットフォームごとのインクリメントサイズ（ハンドル歩進幅）を取得してキャッシュ
		descriptorSizeSRV = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

		// --- 描画先のテクスチャ ---
		// オフスクリーン専用レンダーターゲットバッファの初期化
		InitializeOffscreen();

		// ポストエフェクトの結果を受け取る2枚目のレンダーターゲットの初期化
		InitializePostEffect();
	}

	//=============================================================================
	// SRV のハンドル
	//=============================================================================


	// ===== SRV の CPU 側のハンドル =====
	// インデックスに応じたSRVのCPU側ハンドル計算
	D3D12_CPU_DESCRIPTOR_HANDLE DirectXCommon::GetSrvCPUHandle(uint32_t index) const {
		D3D12_CPU_DESCRIPTOR_HANDLE handle = srvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
		handle.ptr += (descriptorSizeSRV * index);
		return handle;
	}

	// ===== SRV の GPU 側のハンドル =====
	// インデックスに応じたSRVのGPU側（シェーダ参照用）ハンドル計算
	D3D12_GPU_DESCRIPTOR_HANDLE DirectXCommon::GetSrvGPUHandle(uint32_t index) const {
		D3D12_GPU_DESCRIPTOR_HANDLE handle = srvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
		handle.ptr += (descriptorSizeSRV * index);
		return handle;
	}

	//=============================================================================
	// 描画先のテクスチャ（オフスクリーン・ポストエフェクト）
	//=============================================================================


	// ===== 描画先のテクスチャを作る =====
	// RenderTexture（描画先にもテクスチャにもなるリソース）と、そのRTV・SRVの生成
	void DirectXCommon::CreateRenderTexture(
		GpuResource& target,
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle,
		uint32_t srvIndex,
		DXGI_FORMAT format) {

		// リサイズ時は同じ変数を作り直すので、先に古いリソースを手放す
		target.Reset();
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;

		// --- テクスチャを作る ---
		// 1. テクスチャリソースの作成（描画先：D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET を有効化）
		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Width = static_cast<UINT64>(width_);
		resourceDesc.Height = static_cast<UINT>(height_);
		resourceDesc.MipLevels = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.Format = format;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; // レンダーターゲットとしての運用を許可

		D3D12_HEAP_PROPERTIES heapProperties{};
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

		// クリア時の最適化カラー。実際のクリアでも必ず同じ色（kRenderTextureClearColor）を渡す
		D3D12_CLEAR_VALUE clearValue{};
		clearValue.Format = format;
		clearValue.Color[0] = kRenderTextureClearColor[0];
		clearValue.Color[1] = kRenderTextureClearColor[1];
		clearValue.Color[2] = kRenderTextureClearColor[2];
		clearValue.Color[3] = kRenderTextureClearColor[3];

		// 初期状態はテクスチャとして読める PIXEL_SHADER_RESOURCE で生成
		HRESULT hr = device_->CreateCommittedResource(
			&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
			&clearValue, IID_PPV_ARGS(&resource));
		EW_CHECK_HR(hr);

		// --- ビューを作る ---
		// 2. RTV（描画先としてのビュー）の生成
		D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
		rtvDesc.Format = format;
		rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		device_->CreateRenderTargetView(resource.Get(), &rtvDesc, rtvHandle);

		// 3. SRV（テクスチャとして読むためのビュー）を共通ヒープの固定枠へ生成
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = format;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels = 1;
		device_->CreateShaderResourceView(resource.Get(), &srvDesc, GetSrvCPUHandle(srvIndex));

		// 作ったときの状態ごと覚える（以後の遷移は TransitionNow / BarrierBatch で）
		target.Attach(std::move(resource), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	// ===== オフスクリーンの描画先を作る =====
	// シーンを描き込むオフスクリーンレンダリングターゲットのセットアップ
	void DirectXCommon::InitializeOffscreen() {
		// オフスクリーンテクスチャ専用の独立したRTVヒープの生成
		D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
		rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		rtvHeapDesc.NumDescriptors = 1;
		HRESULT hr = device_->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeapOffscreen_));
		EW_CHECK_HR(hr);

		// SRVは共通ヒープの固定枠（index: srvIndexSurface_）を使う
		rtvHandleOffscreen_ = rtvHeapOffscreen_->GetCPUDescriptorHandleForHeapStart();
		CreateRenderTexture(offscreenResource_, rtvHandleOffscreen_, srvIndexSurface_, kSceneColorFormat);
	}

	// ===== ポストエフェクトの描画先を作る =====
	// ポストエフェクトの結果を受け取る2枚目のレンダリングターゲットのセットアップ
	void DirectXCommon::InitializePostEffect() {
		D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
		rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		rtvHeapDesc.NumDescriptors = 1;
		HRESULT hr = device_->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeapPostEffect_));
		EW_CHECK_HR(hr);

		rtvHandlePostEffect_ = rtvHeapPostEffect_->GetCPUDescriptorHandleForHeapStart();
		CreateRenderTexture(postEffectResource_, rtvHandlePostEffect_, srvIndexPostEffect_, kDisplayFormat);
	}

	// ===== オフスクリーンへ描き始める =====
	// オフスクリーン描画の前処理切り替え
	void DirectXCommon::PreDrawToOffscreen() {
		// 1. リソースバリア: 読み込み専用(SRV)から書き込みターゲット(RTV)へ排他遷移
		TransitionNow(commandList_.Get(), offscreenResource_, D3D12_RESOURCE_STATE_RENDER_TARGET);

		// 2. レンダーターゲット出力をメイン画面からオフスクリーンSurfaceへ、深度バッファは共有のものをバインド
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList_->OMSetRenderTargets(1, &rtvHandleOffscreen_, false, &dsvHandle);
		renderTargetFormat_ = kSceneColorFormat;

		// 3. オフスクリーンクリア処理（生成時のClearValueと必ず同じ色でなければならない）
		commandList_->ClearRenderTargetView(rtvHandleOffscreen_, kRenderTextureClearColor.data(), 0, nullptr);
		commandList_->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

		// デスクリプタヒープ、パイプラインのスケール矩形を設定
		const std::array<ID3D12DescriptorHeap*, 1> descriptorHeaps = { srvDescriptorHeap.Get() };
		commandList_->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());
		commandList_->RSSetViewports(1, &viewport_);
		commandList_->RSSetScissorRects(1, &scissorRect_);
	}

	// ===== 描画先をオフスクリーンに戻す（消さない） =====
	void DirectXCommon::BindOffscreen() {
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList_->OMSetRenderTargets(1, &rtvHandleOffscreen_, false, &dsvHandle);
		renderTargetFormat_ = kSceneColorFormat;
		commandList_->RSSetViewports(1, &viewport_);
		commandList_->RSSetScissorRects(1, &scissorRect_);
	}

	// ===== オフスクリーンへ描き終える =====
	// オフスクリーン描画の終了処理
	void DirectXCommon::PostDrawToOffscreen() {
		// リソースバリア: 書き込み完了に伴い、次のメイン描画でテクスチャサンプリング可能な「SRV」へ復帰遷移
		TransitionNow(commandList_.Get(), offscreenResource_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	// ===== ポストエフェクトの結果へ描き始める =====
	// ポストエフェクト結果への描画の前処理切り替え
	void DirectXCommon::PreDrawToPostEffect() {
		// 1. リソースバリア: 読み込み専用(SRV)から書き込みターゲット(RTV)へ排他遷移
		TransitionNow(commandList_.Get(), postEffectResource_, D3D12_RESOURCE_STATE_RENDER_TARGET);

		// 2. 全画面パスは画面全体を必ず塗りつぶすため、深度バッファはバインドしない。
		//    オフスクリーンとバックバッファでDSVを共有している構成なので、ここで巻き込まないのが一番安全
		commandList_->OMSetRenderTargets(1, &rtvHandlePostEffect_, false, nullptr);
		renderTargetFormat_ = kDisplayFormat;

		// 3. 全面が上書きされるのでクリアは本来不要。
		//    ただし描き漏らしたときに前フレームが残ると原因が見えなくなるため、毎回潰しておく
		commandList_->ClearRenderTargetView(rtvHandlePostEffect_, kRenderTextureClearColor.data(), 0, nullptr);

		const std::array<ID3D12DescriptorHeap*, 1> descriptorHeaps = { srvDescriptorHeap.Get() };
		commandList_->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());
		commandList_->RSSetViewports(1, &viewport_);
		commandList_->RSSetScissorRects(1, &scissorRect_);
	}

	// ===== ポストエフェクトの結果へ描き終える =====
	// ポストエフェクト結果への描画の終了処理
	void DirectXCommon::PostDrawToPostEffect() {
		// リソースバリア: Swapchainへのコピーと ImGui::Image の両方がテクスチャとして読むのでSRVへ戻す
		TransitionNow(commandList_.Get(), postEffectResource_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	//=============================================================================
	// 初期化の段階（デバイス・コマンド・スワップチェーン・深度・フェンス）
	//=============================================================================


	// ===== デバイスを作る =====
	// グラフィックスコアとなるDXGI、ハードウェアアダプタ、およびD3D12Deviceの生成初期化
	void DirectXCommon::InitializeDXGIDevice() {
		HRESULT hr = S_FALSE;
		// --- 検査の設定（デバイスより前） ---
#ifdef _DEBUG
		// デバッグビルド時、バリデーションレイヤー（CPU 側の検査）を有効化。グラフィックス ツールが入っていない PC では何もしない
		Microsoft::WRL::ComPtr<ID3D12Debug1> debugController;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController)))) {
			debugController->EnableDebugLayer();
			// GPU 側の検査はとても重い（-gpuvalidation のときだけ）。CPU 側の検査（デバッグレイヤー）はいつも
			debugController->SetEnableGPUBasedValidation(gpuValidation_ ? TRUE : FALSE);
		}
#endif
#ifndef NDEBUG
		// DRED: デバイスが落ちたとき、GPU がどの命令まで進んでいたか（パンくず）とどこのメモリで落ちたかを残す。
		// デバイスを作る前に有効にする必要がある。少し重くなるので Release では切る
		Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dredSettings;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dredSettings)))) {
			dredSettings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			dredSettings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
		}
#endif

		// --- アダプタを選ぶ ---
		hr = CreateDXGIFactory(IID_PPV_ARGS(&dxgiFactory_));
		EW_CHECK_HR(hr);

		// パフォーマンス優先度（GPU_PREFERENCE_HIGH_PERFORMANCE）に基づき、最適なハードウェアアダプタを厳選
		Microsoft::WRL::ComPtr<IDXGIAdapter4> useAdapter;
		if (!useWarp_) {
			for (UINT i = 0; dxgiFactory_->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&useAdapter)) != DXGI_ERROR_NOT_FOUND; ++i) {
				DXGI_ADAPTER_DESC3 adapterDesc{};
				hr = useAdapter->GetDesc3(&adapterDesc);
				EW_CHECK_HR(hr);
				if (!(adapterDesc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE)) { // ソフトウェアラスタライザ（基本低速）を回避
					break;
				}
				useAdapter.Reset();
			}
		}
		// -warp のとき、またはハードウェアの GPU が無いとき（CI の機械など）は、ソフトウェアの GPU（WARP）で描く
		if (!useAdapter) {
			hr = dxgiFactory_->EnumWarpAdapter(IID_PPV_ARGS(&useAdapter));
			EW_CHECK_HR(hr);
			Log(useWarp_ ? "[GPU] using WARP (software) adapter (-warp)\n" : "[GPU] no hardware adapter found, using WARP (software) adapter\n");
		}

		// --- デバイスを作る ---
		// アダプタが対応する最高峰の機能レベル（FeatureLevel 12.2 ～ 12.0）でデバイスをビルド
		constexpr std::array featureLevels = { D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0 };
		for (const D3D_FEATURE_LEVEL featureLevel : featureLevels) {
			hr = D3D12CreateDevice(useAdapter.Get(), featureLevel, IID_PPV_ARGS(&device_));
			if (SUCCEEDED(hr)) break;
		}
		assert(device_ != nullptr);

		// --- 使える機能を調べる ---
		// レイトレ（DXR）が使えるか。影の RayQuery（シェーダの中から光線を飛ばす）は Tier 1.1 から
		{
			D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5{};
			if (SUCCEEDED(device_.As(&device5_))
				&& SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)))) {
				raytracingSupported_ = options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1;
			}
			Log(std::string("[GPU] raytracing (DXR 1.1 inline): ") + (raytracingSupported_ ? "supported" : "not supported (no ray traced shadows)") + "\n");
		}

		// --- 検査で止める設定 ---
#ifdef _DEBUG
		// 警告や危険なAPI発行、破損エラーが起きたタイミングで即座にブレークポイントを発生させるランタイム設定
		Microsoft::WRL::ComPtr<ID3D12InfoQueue> infoQueue;
		if (SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(&infoQueue)))) {
			// **止めるのはデバッガが付いているときだけ。** デバッガの無い PC（配った先）で止めると、止まる先が無くて落ちる。
			// グラフィックス ツールを入れた PC では、GPU やドライバが違うと、こちらで出ない警告が出ることがある（メッセージは出力に残る）
			const BOOL debugger = IsDebuggerPresent();
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, debugger);
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, debugger);
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, debugger);
		}
#endif
	}

	// ===== コマンドを作る =====
	// コマンドキュー、アロケータ、および直接記録コマンドリストの生成
	void DirectXCommon::InitializeCommand() {
		HRESULT hr = S_FALSE;
		D3D12_COMMAND_QUEUE_DESC commandQueueDesc{};
		hr = device_->CreateCommandQueue(&commandQueueDesc, IID_PPV_ARGS(&commandQueue_));
		EW_CHECK_HR(hr);

		// フレームごとにアロケータを持つ（GPU が前のフレームを描いている間に、次のフレームを記録できるように）
		for (auto& allocator : commandAllocators_) {
			hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
			EW_CHECK_HR(hr);
		}

		hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, commandAllocators_[0].Get(), nullptr, IID_PPV_ARGS(&commandList_));
		EW_CHECK_HR(hr);
	}

	// ===== スワップチェーンを作る =====
	// OSウィンドウハンドルと紐づくフリップ効果（FLIP_DISCARD）型のダブルバッファスワップチェーンを生成
	void DirectXCommon::InitializeSwapChain() {
		HRESULT hr = S_FALSE;
		HWND hWnd = WinApp::GetInstance()->GetHwnd();

		BOOL allowTearing = FALSE;
		if (SUCCEEDED(dxgiFactory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing)))) {
			tearingSupported_ = (allowTearing == TRUE);
		}
		swapChainFlags_ = tearingSupported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

		DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
		swapChainDesc.Width = width_;
		swapChainDesc.Height = height_;
		swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		swapChainDesc.SampleDesc.Count = 1;
		swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		swapChainDesc.BufferCount = 2; // ダブルバッファリング
		swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
		swapChainDesc.Flags = swapChainFlags_;

		Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
		hr = dxgiFactory_->CreateSwapChainForHwnd(commandQueue_.Get(), hWnd, &swapChainDesc, nullptr, nullptr, &swapChain1);
		EW_CHECK_HR(hr);
		hr = swapChain1.As(&swapChain_);
		EW_CHECK_HR(hr);
	}

	// ===== 画面の描画先（バックバッファの RTV）を作る =====
	// スワップチェーンからバックバッファリソースを抽出し、それぞれのRTVを作成
	void DirectXCommon::InitializeRenderTargets() {
		HRESULT hr = S_FALSE;
		D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
		rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		rtvHeapDesc.NumDescriptors = 2;
		hr = device_->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap_));
		EW_CHECK_HR(hr);

		backBuffers_.resize(2);
		const uint32_t descriptorSizeRTV = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		D3D12_CPU_DESCRIPTOR_HANDLE rtvStartHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();

		for (uint32_t i = 0; i < 2; ++i) {
			hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i].resource));
			EW_CHECK_HR(hr);

			D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
			rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

			D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvStartHandle;
			rtvHandle.ptr += (i * descriptorSizeRTV);
			device_->CreateRenderTargetView(backBuffers_[i].Get(), &rtvDesc, rtvHandle);
		}
	}

	// ===== 深度バッファを作る =====
	// 深度バッファ(24bit Depth / 8bit Stencil)の生成とDSVの構築
	void DirectXCommon::InitializeDepthStencil() {
		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Width = width_;
		resourceDesc.Height = height_;
		resourceDesc.MipLevels = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

		D3D12_HEAP_PROPERTIES heapProperties{};
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

		D3D12_CLEAR_VALUE depthClearValue{};
		depthClearValue.DepthStencil.Depth = 1.0f;
		depthClearValue.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;

		HRESULT hr = device_->CreateCommittedResource(
			&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_DEPTH_WRITE, &depthClearValue,
			IID_PPV_ARGS(&depthStencilResource_));
		EW_CHECK_HR(hr);

		D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
		dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		dsvHeapDesc.NumDescriptors = 1;
		hr = device_->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&dsvHeap_));
		EW_CHECK_HR(hr);

		D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
		dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		device_->CreateDepthStencilView(depthStencilResource_.Get(), &dsvDesc, dsvHeap_->GetCPUDescriptorHandleForHeapStart());
	}

	// ===== フェンスを作る =====
	// CPU-GPU間の同期を取るためのFenceオブジェクト生成
	void DirectXCommon::InitializeFence() {
		HRESULT hr = device_->CreateFence(fenceValue_, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
		EW_CHECK_HR(hr);
		fenceEvent_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
		assert(fenceEvent_ != nullptr);
	}

	//=============================================================================
	// フレームの始まりと終わり
	//=============================================================================


	// ===== 画面へ描き始める =====
	// 毎フレームの標準描画開始手続き
	void DirectXCommon::PreDraw() {
		UINT backBufferIndex = swapChain_->GetCurrentBackBufferIndex();

		// 1. リソースバリア遷移: 前フレームの画面表示(Present)から今回の書き込み(RenderTarget)へ排他ロック
		TransitionNow(commandList_.Get(), backBuffers_[backBufferIndex], D3D12_RESOURCE_STATE_RENDER_TARGET);

		// 2. アクティブなRTVとDSVのディスクリプタハンドルを設定
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		rtvHandle.ptr += backBufferIndex * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList_->OMSetRenderTargets(1, &rtvHandle, false, &dsvHandle);
		renderTargetFormat_ = kDisplayFormat;

		// 3. メインカラー画面と深度画面を一括初期化クリア（深い青っぽい色）
		constexpr std::array clearColor = { 0.1f, 0.25f, 0.5f, 1.0f };
		commandList_->ClearRenderTargetView(rtvHandle, clearColor.data(), 0, nullptr);
		commandList_->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

		// シェーダテクスチャアクセス用の共通DescriptorHeapをコマンドリストへ常時バインド
		const std::array<ID3D12DescriptorHeap*, 1> descriptorHeaps = { srvDescriptorHeap.Get() };
		DirectXCommon::GetInstance()->GetCommandList()->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());

		// 4. 標準の解像度矩形に準拠したビューポート、シザーエリアの強制設定
		commandList_->RSSetViewports(1, &viewport_);
		commandList_->RSSetScissorRects(1, &scissorRect_);
	}

	// ===== 画面へ描き終えて出す =====
	// 毎フレームの描画確定および画面更新手続き
	void DirectXCommon::PostDraw() {
		UINT backBufferIndex = swapChain_->GetCurrentBackBufferIndex();

		// --- 命令を流して画面に出す ---
		// 1. リソースバリア遷移: レンダリング完了に伴い、RenderTargetから「画面表示(Present)」状態へ引き渡し
		TransitionNow(commandList_.Get(), backBuffers_[backBufferIndex], D3D12_RESOURCE_STATE_PRESENT);

		// 2. コマンドリストの蓄積命令を完了し、キュー（GPU）へ一斉投入して実行
		HRESULT hr = commandList_->Close();
		EW_CHECK_HR(hr);
		const std::array<ID3D12CommandList*, 1> commandLists = { commandList_.Get() };
		commandQueue_->ExecuteCommandLists(static_cast<UINT>(commandLists.size()), commandLists.data());

		// 3. フリップ（画面入れ替え）。同期間隔は FrameTimer が決める（0で垂直同期を待たない）
		const UINT presentFlags = (presentSyncInterval_ == 0 && tearingSupported_) ? DXGI_PRESENT_ALLOW_TEARING : 0;
		// デバイスが落ちたことが一番最初に分かるのはここ（重すぎるシェーダで TDR になった、など）
		EW_CHECK_HR(swapChain_->Present(presentSyncInterval_, presentFlags));

		// --- 次のフレームの枠へ進む ---
		// 4. このフレームの終わりにフェンスを打つ（GPU がここまで来たら、このフレームの物は全部捨ててよい）
		fenceValue_++;
		commandQueue_->Signal(fence_.Get(), fenceValue_);
		frameFenceValues_[frameIndex_] = fenceValue_;

		// 5. 次の枠へ。**待つのは、その枠を前に使ったフレーム（2つ前）だけ。** 直前のフレームは GPU が描いていてよい
		frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
		WaitForFenceValue(frameFenceValues_[frameIndex_]);

		hr = commandAllocators_[frameIndex_]->Reset();
		EW_CHECK_HR(hr);
		hr = commandList_->Reset(commandAllocators_[frameIndex_].Get(), nullptr);
		EW_CHECK_HR(hr);

		// 6. その枠のフレームは GPU が終えたので、そこで預かった物を返す・捨てる。リングも頭から使い直す
		RecycleFrame(frameIndex_);
		uploadBytesLastFrame_ = uploadRing_.GetUsedBytes();
		uploadRing_.BeginFrame(frameIndex_);
		++frameNumber_;
	}

	// ===== フェンスがその値に届くまで待つ =====
	void DirectXCommon::WaitForFenceValue(uint64_t value) {
		if (value == 0 || fence_->GetCompletedValue() >= value) { return; }
		fence_->SetEventOnCompletion(value, fenceEvent_);
		WaitForSingleObject(fenceEvent_, INFINITE);
	}

	//=============================================================================
	// GPU が使い終わってから捨てる
	//=============================================================================


	// ===== その枠で預かった物を返す・捨てる =====
	void DirectXCommon::RecycleFrame(uint32_t frameIndex) {
		auto& srv = pendingSrvIndices_[frameIndex];
		freeSrvIndices_.insert(freeSrvIndices_.end(), srv.begin(), srv.end());
		srv.clear();
		pendingReleases_[frameIndex].clear();
		deferredDeletes_[frameIndex].clear();
	}

	// ===== GPU が使い終わってから消す物を預かる =====
	void DirectXCommon::DeferDelete(std::shared_ptr<void> object) {
		if (object) { deferredDeletes_[frameIndex_].push_back(std::move(object)); }
	}

	// ===== GPU が使い終わってから手放すリソースを預かる =====
	void DirectXCommon::ReleaseAfterGpu(Microsoft::WRL::ComPtr<ID3D12Resource> resource) {
		pendingReleases_[frameIndex_].push_back(std::move(resource));
	}

	//=============================================================================
	// レイトレ
	//=============================================================================


	// ===== DXR の命令を持つコマンドリスト =====
	ID3D12GraphicsCommandList4* DirectXCommon::GetCommandList4() const {
		if (!raytracingSupported_) { return nullptr; }
		// 同じコマンドリストの別の版（DXR の命令を持つ）。リストそのものは使い回すので、毎回聞いてよい
		Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> list4;
		return SUCCEEDED(commandList_.As(&list4)) ? list4.Get() : nullptr;
	}

	//=============================================================================
	// 絵を PNG に書き出す
	//=============================================================================


	// ===== ゲームの最終の絵を書き出す =====
	bool DirectXCommon::CaptureFinalImage(const std::wstring& path, std::string& error) {
		if (!postEffectResource_.Get()) { error = "no final image"; return false; }
		return CaptureResource(postEffectResource_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, path, error);
	}

	// ===== 画面に出す絵（ImGui 入り）を書き出す =====
	bool DirectXCommon::CaptureScreen(const std::wstring& path, std::string& error) {
		const UINT index = swapChain_->GetCurrentBackBufferIndex();
		if (index >= backBuffers_.size()) { error = "no back buffer"; return false; }
		// 写したあとも、PostDraw が PRESENT へ移すまで描き込み中の状態に戻しておく
		return CaptureResource(backBuffers_[index], D3D12_RESOURCE_STATE_RENDER_TARGET, path, error);
	}

	// ===== テクスチャを読み戻して PNG に書く =====
	bool DirectXCommon::CaptureResource(GpuResource& resource, D3D12_RESOURCE_STATES restore, const std::wstring& path, std::string& error) {
		ID3D12Resource* source = resource.Get();
		if (!source) { error = "no image"; return false; }
		const D3D12_RESOURCE_DESC desc = source->GetDesc();

		// --- 読み戻し用のバッファを作る ---
		// テクスチャは行の幅が 256 バイト境界にそろうので、その並びで読み戻し用のバッファへ写す
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
		UINT rows = 0;
		UINT64 rowBytes = 0;
		UINT64 totalBytes = 0;
		device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);

		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC bufferDesc{};
		bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		bufferDesc.Width = totalBytes;
		bufferDesc.Height = 1;
		bufferDesc.DepthOrArraySize = 1;
		bufferDesc.MipLevels = 1;
		bufferDesc.SampleDesc.Count = 1;
		bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		EW_CHECK_HR(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)));

		// --- GPU でバッファへ写す ---
		TransitionNow(commandList_.Get(), resource, D3D12_RESOURCE_STATE_COPY_SOURCE);
		D3D12_TEXTURE_COPY_LOCATION dst{};
		dst.pResource = readback.Get();
		dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		dst.PlacedFootprint = footprint;
		D3D12_TEXTURE_COPY_LOCATION src{};
		src.pResource = source;
		src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		src.SubresourceIndex = 0;
		commandList_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
		TransitionNow(commandList_.Get(), resource, restore);

		// ここまでを GPU に流して終わるのを待つ（この後のフレームの記録は、新しく開き直したリストへ続く）
		WaitForGPU();

		// --- 画像にして PNG に書く ---
		uint8_t* mapped = nullptr;
		const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(totalBytes) };
		EW_CHECK_HR(readback->Map(0, &readRange, reinterpret_cast<void**>(&mapped)));
		DirectX::ScratchImage image;
		HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, footprint.Footprint.Width, footprint.Footprint.Height, 1, 1);
		if (SUCCEEDED(hr)) {
			const DirectX::Image* out = image.GetImage(0, 0, 0);
			for (UINT y = 0; y < footprint.Footprint.Height; ++y) {
				uint8_t* row = out->pixels + y * out->rowPitch;
				std::memcpy(row, mapped + footprint.Offset + y * footprint.Footprint.RowPitch, footprint.Footprint.Width * 4);
				// 描画先の a は合成の都合の値なので、画像としては不透明にする
				for (UINT x = 0; x < footprint.Footprint.Width; ++x) { row[x * 4 + 3] = 255; }
			}
			std::filesystem::create_directories(std::filesystem::path(path).parent_path());
			hr = DirectX::SaveToWICFile(*out, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str());
		}
		const D3D12_RANGE noWrite{ 0, 0 };
		readback->Unmap(0, &noWrite);
		if (FAILED(hr)) {
			error = std::format("cannot write PNG (HRESULT 0x{:08X})", static_cast<unsigned>(hr));
			return false;
		}
		return true;
	}

	//=============================================================================
	// デバイスが落ちたとき
	//=============================================================================


	// ===== 落ちた理由と DRED をログに書く =====
	void DirectXCommon::ReportDeviceRemoved() const {
		if (!device_) { return; }
		const HRESULT reason = device_->GetDeviceRemovedReason();
		Log(std::format("[GPU] device removed reason: 0x{:08X}\n", static_cast<unsigned>(reason)));

		Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedData> dred;
		if (FAILED(device_->QueryInterface(IID_PPV_ARGS(&dred)))) {
			Log("[GPU] DRED is not available (Release build, or not supported)\n");
			return;
		}

		// --- パンくず ---
		// パンくず: コマンドリストごとに、GPU が最後に終えた命令の番号と、その命令の種類
		D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT breadcrumbs{};
		if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&breadcrumbs))) {
			for (const D3D12_AUTO_BREADCRUMB_NODE* node = breadcrumbs.pHeadAutoBreadcrumbNode; node; node = node->pNext) {
				const UINT32 done = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
				if (done >= node->BreadcrumbCount) { continue; } // 最後まで終わったリストは関係ない
				Log(std::format("[GPU] command list '{}': stopped at {} / {} (next op = {})\n",
					node->pCommandListDebugNameA ? node->pCommandListDebugNameA : "?",
					done, node->BreadcrumbCount,
					node->pCommandHistory ? static_cast<int>(node->pCommandHistory[done]) : -1));
			}
		}

		// --- ページフォールト ---
		// ページフォールト: 消えた（または無い）メモリを GPU が読んだときの番地
		D3D12_DRED_PAGE_FAULT_OUTPUT pageFault{};
		if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&pageFault)) && pageFault.PageFaultVA != 0) {
			Log(std::format("[GPU] page fault at GPU VA 0x{:X}\n",
				static_cast<unsigned long long>(pageFault.PageFaultVA)));
		}
	}

	//=============================================================================
	// GPU を待つ・大きさを変える
	//=============================================================================


	// ===== GPU が全部終わるまで待つ =====
	// 現在積まれている命令を即時終了・実行し、GPUの完了までCPUスレッドを同期的フリーズさせる関数
	void DirectXCommon::WaitForGPU() {
		HRESULT hr = commandList_->Close();
		EW_CHECK_HR(hr);

		const std::array<ID3D12CommandList*, 1> commandLists = { commandList_.Get() };
		commandQueue_->ExecuteCommandLists(static_cast<UINT>(commandLists.size()), commandLists.data());

		fenceValue_++;
		commandQueue_->Signal(fence_.Get(), fenceValue_);
		WaitForFenceValue(fenceValue_);

		// GPU が全部終わったので、どの枠で預かった物も捨ててよい
		for (uint32_t i = 0; i < kFramesInFlight; ++i) {
			frameFenceValues_[i] = 0;
			RecycleFrame(i);
		}

		hr = commandAllocators_[frameIndex_]->Reset();
		EW_CHECK_HR(hr);
		hr = commandList_->Reset(commandAllocators_[frameIndex_].Get(), nullptr);
		EW_CHECK_HR(hr);

		// リングも頭から。フレームの番号を進めて、前に写した定数を写し直させる（同じ場所が上書きされるため）
		uploadRing_.BeginFrame(frameIndex_);
		++frameNumber_;
	}

	// ===== 画面の大きさを変える =====
	// 動的なウィンドウサイズ変更（解像度リサイズ）への対応処理
	void DirectXCommon::ResizeBuffers(int32_t width, int32_t height) {
		if (width == width_ && height == height_) return;
		if (width <= 0 || height <= 0) return;

		// ① 現在実行中のコマンドがGPU側で完全に消費されるまで安全に待機
		WaitForGPU();

		// ② スワップチェーンの再構成前に、バインド中であるバックバッファのCOM参照ポインタを一度完全リセット
		for (auto& buf : backBuffers_) {
			buf.Reset();
		}

		// ③ DXGIスワップチェーンに対してサイズ変更要求を発行 (既存バッファ数・フォーマット維持)
		//    フラグは作ったときと同じものを渡す。ティアリング許可は後から足し引きできません
		HRESULT hr = swapChain_->ResizeBuffers(
			0, static_cast<UINT>(width), static_cast<UINT>(height),
			DXGI_FORMAT_UNKNOWN, swapChainFlags_);
		EW_CHECK_HR(hr);

		width_ = width;
		height_ = height;

		// ④ リサイズされた新しいバックバッファを再取得し、既存のヒープメモリを再利用してRTVを再生成
		{
			const uint32_t stride =
				device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
			D3D12_CPU_DESCRIPTOR_HANDLE base = rtvHeap_->GetCPUDescriptorHandleForHeapStart();

			for (uint32_t i = 0; i < 2; ++i) {
				hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i].resource));
				EW_CHECK_HR(hr);

				D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
				rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
				rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

				D3D12_CPU_DESCRIPTOR_HANDLE handle = base;
				handle.ptr += i * stride;
				device_->CreateRenderTargetView(backBuffers_[i].Get(), &rtvDesc, handle);
			}
		}

		// ⑤ 深度ステンシルバッファを新しいアスペクト比サイズで再コミット生成（DSVヒープはそのまま流用）
		{
			depthStencilResource_.Reset();

			D3D12_RESOURCE_DESC desc{};
			desc.Width = static_cast<UINT>(width_);
			desc.Height = static_cast<UINT>(height_);
			desc.MipLevels = 1;
			desc.DepthOrArraySize = 1;
			desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			desc.SampleDesc.Count = 1;
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

			D3D12_HEAP_PROPERTIES heapProps{};
			heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

			D3D12_CLEAR_VALUE clearVal{};
			clearVal.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			clearVal.DepthStencil.Depth = 1.0f;

			hr = device_->CreateCommittedResource(
				&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearVal,
				IID_PPV_ARGS(&depthStencilResource_));
			EW_CHECK_HR(hr);

			D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
			dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
			device_->CreateDepthStencilView(
				depthStencilResource_.Get(), &dsvDesc,
				dsvHeap_->GetCPUDescriptorHandleForHeapStart());
		}

		// ⑥ 2枚のRenderTexture（シーン描画用・ポストエフェクト結果用）も新解像度に追従して再構築。
		//    RTVヒープ自体は作り直さず、同じディスクリプタ位置へビューを上書きする
		CreateRenderTexture(offscreenResource_, rtvHandleOffscreen_, srvIndexSurface_, kSceneColorFormat);
		CreateRenderTexture(postEffectResource_, rtvHandlePostEffect_, srvIndexPostEffect_, kDisplayFormat);

		// ⑦ 標準の各種ビューポートパラメータ、シザー設定領域を新アスペクト比幅へ適合更新
		viewport_.Width = static_cast<FLOAT>(width_);
		viewport_.Height = static_cast<FLOAT>(height_);
		scissorRect_.right = width_;
		scissorRect_.bottom = height_;
	}

	//=============================================================================
	// SRV の枠
	//=============================================================================


	// ===== SRV の枠を借りる =====
	// デスクリプタヒープ内のSRV空きインデックス割り当て (アサート上限チェック付き)
	uint32_t DirectXCommon::AllocateSrvIndex() {
		// 返却済みの枠があれば使い回す。実行中に生成・破棄を繰り返しても枠が尽きないようにするため
		if (!freeSrvIndices_.empty()) {
			uint32_t recycled = freeSrvIndices_.back();
			freeSrvIndices_.pop_back();
			return recycled;
		}

		uint32_t index = nextSrvIndex_++;
		// 確保数が初期予約したヒープの上限を超えてクラッシュを招かないように事前トラップ
		assert(index < kMaxSrvCount && "SRVディスクリプタヒープの上限を超えました！ kMaxSrvCount を増やしてください");
		return index;
	}

	// ===== SRV の枠を返す =====
	void DirectXCommon::FreeSrvIndex(uint32_t index) {
		// システム予約枠は返却対象外
		if (index < kReservedSrvCount || index >= kMaxSrvCount) {
			return;
		}

		// この場で freeSrvIndices_ に入れると、GPUがまだ読んでいる可能性のある
		// ディスクリプタを同じフレーム内で上書きしてしまう。1フレーム寝かせる
		pendingSrvIndices_[frameIndex_].push_back(index);
	}

	//=============================================================================
	// バッファとビューを作る
	//=============================================================================


	// ===== 構造化バッファの SRV を作る =====
	// GPU構造化バッファ(StructuredBuffer)用SRVの構築
	void DirectXCommon::CreateBufferSRV(
		ID3D12Resource* resource,
		uint32_t srvIndex,
		UINT numElements,
		UINT structureByteStride
	) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = DXGI_FORMAT_UNKNOWN; // 構造化バッファはUNKNOWNを指定
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		srvDesc.Buffer.FirstElement = 0;
		srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
		srvDesc.Buffer.NumElements = numElements;
		srvDesc.Buffer.StructureByteStride = structureByteStride;

		device_->CreateShaderResourceView(resource, &srvDesc, GetSrvCPUHandle(srvIndex));
	}

	// ===== CPU から書けるバッファを作る =====
	// 定数バッファ・頂点等用 UPLOAD リソースの作成
	Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateBufferResource(size_t sizeInBytes) {
		D3D12_HEAP_PROPERTIES uploadHeapProperties{};
		uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD; // CPUからの定常書き込みマッピング用

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Width = sizeInBytes;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		Microsoft::WRL::ComPtr <ID3D12Resource> resource = nullptr;
		HRESULT hr = device_->CreateCommittedResource(
			&uploadHeapProperties,
			D3D12_HEAP_FLAG_NONE,
			&resourceDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			nullptr,
			IID_PPV_ARGS(&resource));

		EW_CHECK_HR(hr);
		return resource;
	}

	// ===== GPU から書けるバッファを作る =====
	// ComputeShader高速ランダムアクセス用 DEFAULT (UAV対応) リソースの作成
	Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateUAVBufferResource(size_t sizeInBytes) {
		D3D12_HEAP_PROPERTIES defaultHeapProperties{};
		defaultHeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT; // VRAM常駐、CPU直接アクセス不可

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Width = sizeInBytes;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS; // UAVフラグを有効化

		Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
		HRESULT hr = device_->CreateCommittedResource(
			&defaultHeapProperties,
			D3D12_HEAP_FLAG_NONE,
			&resourceDesc,
			D3D12_RESOURCE_STATE_COMMON, // 初期共通ステート
			nullptr,
			IID_PPV_ARGS(&resource));

		EW_CHECK_HR(hr);
		return resource;
	}

	// ===== 構造化バッファの UAV を作る =====
	// UAV（Unordered Access View）ビューの構築
	void DirectXCommon::CreateBufferUAV(ID3D12Resource* resource, uint32_t uavIndex, UINT numElements, UINT structureByteStride) {
		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
		uavDesc.Format = DXGI_FORMAT_UNKNOWN;
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
		uavDesc.Buffer.FirstElement = 0;
		uavDesc.Buffer.NumElements = numElements;
		uavDesc.Buffer.CounterOffsetInBytes = 0;
		uavDesc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
		uavDesc.Buffer.StructureByteStride = structureByteStride;

		// カウンターリソースは未使用のため第二引数は nullptr
		device_->CreateUnorderedAccessView(resource, nullptr, &uavDesc, GetSrvCPUHandle(uavIndex));
	}

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== 終了 =====
	// OSハンドルリソースの明示的解放
	void DirectXCommon::Finalize() {
		for (uint32_t i = 0; i < kFramesInFlight; ++i) { RecycleFrame(i); }
		uploadRing_.Finalize();
		if (fenceEvent_) {
			CloseHandle(fenceEvent_);
			fenceEvent_ = nullptr;
		}
	}

	// ===== シングルトン破棄 =====
	void DirectXCommon::Destroy() {
		instance.reset();
	}
} // namespace EwanEngine