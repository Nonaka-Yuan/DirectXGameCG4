#include "DirectXCommon.h"
#include "Base/WinApp.h"
#include <cassert>
#include <format>

namespace EwanEngine {
	DirectXCommon* DirectXCommon::instance = nullptr;

	DirectXCommon* DirectXCommon::GetInstance() {
		if (instance == nullptr) {
			instance = new DirectXCommon();
		}
		return instance;
	}

	void DirectXCommon::Initialize(int32_t width, int32_t height) {
		width_ = width;
		height_ = height;

		// サブシステムを順に初期化
		InitializeDXGIDevice();
		InitializeCommand();
		InitializeSwapChain();
		InitializeRenderTargets();
		InitializeDepthStencil();
		InitializeFence();

		// ビューポートとシザー矩形の初期化
		viewport_.Width = (FLOAT)width_;
		viewport_.Height = (FLOAT)height_;
		viewport_.TopLeftX = 0;
		viewport_.TopLeftY = 0;
		viewport_.MinDepth = 0.0f;
		viewport_.MaxDepth = 1.0f;

		scissorRect_.left = 0;
		scissorRect_.right = width_;
		scissorRect_.top = 0;
		scissorRect_.bottom = height_;

		// 1. SRV用デスクリプタヒープの生成
		D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc = {};
		srvHeapDesc.NumDescriptors = 128; // 必要な数
		srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; // シェーダーから見えるように

		HRESULT hr = device_->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&srvDescriptorHeap));
		assert(SUCCEEDED(hr));

		// 2. サイズを取得しておく
		descriptorSizeSRV = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

		InitializeOffscreen();
	}

	D3D12_CPU_DESCRIPTOR_HANDLE DirectXCommon::GetSrvCPUHandle(uint32_t index) const {
		D3D12_CPU_DESCRIPTOR_HANDLE handle = srvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
		handle.ptr += (descriptorSizeSRV * index);
		return handle;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE DirectXCommon::GetSrvGPUHandle(uint32_t index) const {
		D3D12_GPU_DESCRIPTOR_HANDLE handle = srvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
		handle.ptr += (descriptorSizeSRV * index);
		return handle;
	}

	void DirectXCommon::InitializeOffscreen() {
		HRESULT hr = S_FALSE;

		// 1. テクスチャリソースの作成 (描画先として許可するフラグを立てる)
		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Width = width_;
		resourceDesc.Height = height_;
		resourceDesc.MipLevels = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; // 重要

		D3D12_HEAP_PROPERTIES heapProperties{};
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

		D3D12_CLEAR_VALUE clearValue{};
		clearValue.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		clearValue.Color[0] = 0.1f;
		clearValue.Color[1] = 0.2f;
		clearValue.Color[2] = 0.3f;
		clearValue.Color[3] = 1.0f;

		hr = device_->CreateCommittedResource(
			&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, // 最初はテクスチャとして読める状態
			&clearValue, IID_PPV_ARGS(&surfaceResource_));
		assert(SUCCEEDED(hr));

		// 2. RTV用ヒープの生成とRTV作成
		D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
		rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		rtvHeapDesc.NumDescriptors = 1;
		hr = device_->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeapOffscreen_));
		assert(SUCCEEDED(hr));

		rtvHandleOffscreen_ = rtvHeapOffscreen_->GetCPUDescriptorHandleForHeapStart();
		D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
		rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		device_->CreateRenderTargetView(surfaceResource_.Get(), &rtvDesc, rtvHandleOffscreen_);

		// 3. SRV（テクスチャ）作成 (既存の srvDescriptorHeap の index 3 を使用)
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels = 1;

		device_->CreateShaderResourceView(surfaceResource_.Get(), &srvDesc, GetSrvCPUHandle(srvIndexSurface_));
	}

	void DirectXCommon::PreDrawToOffscreen() {
		// 1. リソースバリア: 読み込み用(SRV)から書き込み用(RTV)へ状態遷移
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = surfaceResource_.Get();
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		commandList_->ResourceBarrier(1, &barrier);

		// 2. 描画先をSurfaceとDepthStencilに変更
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList_->OMSetRenderTargets(1, &rtvHandleOffscreen_, false, &dsvHandle);

		// 3. 画面（Surface）クリア
		float clearColor[] = { 0.1f, 0.2f, 0.3f, 1.0f }; // 背景色
		commandList_->ClearRenderTargetView(rtvHandleOffscreen_, clearColor, 0, nullptr);
		commandList_->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

		// デスクリプタヒープやビューポートの設定は通常のPreDrawと同じ
		ID3D12DescriptorHeap* descriptorHeaps[] = { srvDescriptorHeap.Get() };
		commandList_->SetDescriptorHeaps(1, descriptorHeaps);
		commandList_->RSSetViewports(1, &viewport_);
		commandList_->RSSetScissorRects(1, &scissorRect_);
	}

	void DirectXCommon::PostDrawToOffscreen() {
		// リソースバリア: 書き込み用(RTV)から読み込み用(SRV)へ状態遷移
		// これで次の本番描画時にテクスチャとして使えるようになります
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = surfaceResource_.Get();
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		commandList_->ResourceBarrier(1, &barrier);
	}

	void DirectXCommon::InitializeDXGIDevice() {
		HRESULT hr = S_FALSE;
#ifdef _DEBUG
		Microsoft::WRL::ComPtr<ID3D12Debug1> debugController;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController)))) {
			debugController->EnableDebugLayer();
			debugController->SetEnableGPUBasedValidation(TRUE);
		}
#endif

		hr = CreateDXGIFactory(IID_PPV_ARGS(&dxgiFactory_));
		assert(SUCCEEDED(hr));

		Microsoft::WRL::ComPtr<IDXGIAdapter4> useAdapter;
		for (UINT i = 0; dxgiFactory_->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&useAdapter)) != DXGI_ERROR_NOT_FOUND; ++i) {
			DXGI_ADAPTER_DESC3 adapterDesc{};
			hr = useAdapter->GetDesc3(&adapterDesc);
			assert(SUCCEEDED(hr));
			if (!(adapterDesc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE)) {
				break;
			}
			useAdapter.Reset();
		}

		D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0 };
		for (size_t i = 0; i < _countof(featureLevels); ++i) {
			hr = D3D12CreateDevice(useAdapter.Get(), featureLevels[i], IID_PPV_ARGS(&device_));
			if (SUCCEEDED(hr)) break;
		}
		assert(device_ != nullptr);

#ifdef _DEBUG
		Microsoft::WRL::ComPtr<ID3D12InfoQueue> infoQueue;
		if (SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(&infoQueue)))) {
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, true);
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, true);
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, true);
		}
#endif
	}

	void DirectXCommon::InitializeCommand() {
		HRESULT hr = S_FALSE;
		D3D12_COMMAND_QUEUE_DESC commandQueueDesc{};
		hr = device_->CreateCommandQueue(&commandQueueDesc, IID_PPV_ARGS(&commandQueue_));
		assert(SUCCEEDED(hr));

		hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commandAllocator_));
		assert(SUCCEEDED(hr));

		hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, commandAllocator_.Get(), nullptr, IID_PPV_ARGS(&commandList_));
		assert(SUCCEEDED(hr));
	}

	void DirectXCommon::InitializeSwapChain() {
		HRESULT hr = S_FALSE;
		HWND hWnd = WinApp::GetInstance()->GetHwnd();

		DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
		swapChainDesc.Width = width_;
		swapChainDesc.Height = height_;
		swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		swapChainDesc.SampleDesc.Count = 1;
		swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		swapChainDesc.BufferCount = 2;
		swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

		Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
		hr = dxgiFactory_->CreateSwapChainForHwnd(commandQueue_.Get(), hWnd, &swapChainDesc, nullptr, nullptr, &swapChain1);
		assert(SUCCEEDED(hr));
		hr = swapChain1.As(&swapChain_);
		assert(SUCCEEDED(hr));
	}

	void DirectXCommon::InitializeRenderTargets() {
		HRESULT hr = S_FALSE;
		D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
		rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		rtvHeapDesc.NumDescriptors = 2;
		hr = device_->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap_));
		assert(SUCCEEDED(hr));

		backBuffers_.resize(2);
		const uint32_t descriptorSizeRTV = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		D3D12_CPU_DESCRIPTOR_HANDLE rtvStartHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();

		for (uint32_t i = 0; i < 2; ++i) {
			hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i]));
			assert(SUCCEEDED(hr));

			D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
			rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

			D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvStartHandle;
			rtvHandle.ptr += (i * descriptorSizeRTV);
			device_->CreateRenderTargetView(backBuffers_[i].Get(), &rtvDesc, rtvHandle);
		}
	}

	void DirectXCommon::InitializeDepthStencil() {
		// 深度バッファリソースの生成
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
		assert(SUCCEEDED(hr));

		// DSVヒープの生成
		D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
		dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		dsvHeapDesc.NumDescriptors = 1;
		hr = device_->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&dsvHeap_));
		assert(SUCCEEDED(hr));

		// DSVの生成
		D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
		dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		device_->CreateDepthStencilView(depthStencilResource_.Get(), &dsvDesc, dsvHeap_->GetCPUDescriptorHandleForHeapStart());
	}

	void DirectXCommon::InitializeFence() {
		HRESULT hr = device_->CreateFence(fenceValue_, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
		assert(SUCCEEDED(hr));
		fenceEvent_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
		assert(fenceEvent_ != nullptr);
	}

	void DirectXCommon::PreDraw() {
		UINT backBufferIndex = swapChain_->GetCurrentBackBufferIndex();

		// 1. リソースバリアを Transition (Present -> RenderTarget)
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = backBuffers_[backBufferIndex].Get();
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		commandList_->ResourceBarrier(1, &barrier);

		// 2. RTVとDSVのハンドルを取得してセット
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		rtvHandle.ptr += backBufferIndex * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList_->OMSetRenderTargets(1, &rtvHandle, false, &dsvHandle);

		// 3. 画面クリア (青っぽい色)
		float clearColor[] = { 0.1f, 0.25f, 0.5f, 1.0f };
		commandList_->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
		commandList_->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

		// 描画用のDescriptorHeapの設定
		ID3D12DescriptorHeap* descriptorHeaps[] = { srvDescriptorHeap.Get() };
		DirectXCommon::GetInstance()->GetCommandList()->SetDescriptorHeaps(1, descriptorHeaps);

		// 4. ビューポートとシザー矩形の設定
		commandList_->RSSetViewports(1, &viewport_);
		commandList_->RSSetScissorRects(1, &scissorRect_);
	}

	void DirectXCommon::PostDraw() {
		UINT backBufferIndex = swapChain_->GetCurrentBackBufferIndex();

		// 1. リソースバリアを Transition (RenderTarget -> Present)
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = backBuffers_[backBufferIndex].Get();
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
		commandList_->ResourceBarrier(1, &barrier);

		// 2. コマンドリストを閉じて実行
		HRESULT hr = commandList_->Close();
		assert(SUCCEEDED(hr));
		ID3D12CommandList* commandLists[] = { commandList_.Get() };
		commandQueue_->ExecuteCommandLists(1, commandLists);

		// 3. 画面フリップ
		swapChain_->Present(1, 0);

		// 4. GPUの処理完了を待つ (Fence)
		fenceValue_++;
		commandQueue_->Signal(fence_.Get(), fenceValue_);
		if (fence_->GetCompletedValue() < fenceValue_) {
			fence_->SetEventOnCompletion(fenceValue_, fenceEvent_);
			WaitForSingleObject(fenceEvent_, INFINITE);
		}

		// 5. コマンドアロケータとリストをリセットして次のフレームに備える
		hr = commandAllocator_->Reset();
		assert(SUCCEEDED(hr));
		hr = commandList_->Reset(commandAllocator_.Get(), nullptr);
		assert(SUCCEEDED(hr));
	}

	void DirectXCommon::WaitForGPU() {
		// 1. コマンドリストを閉じる
		HRESULT hr = commandList_->Close();
		assert(SUCCEEDED(hr));

		// 2. コマンドリストを実行
		ID3D12CommandList* commandLists[] = { commandList_.Get() };
		commandQueue_->ExecuteCommandLists(1, commandLists);

		// 3. フェンスで待機
		fenceValue_++;
		commandQueue_->Signal(fence_.Get(), fenceValue_);
		if (fence_->GetCompletedValue() < fenceValue_) {
			fence_->SetEventOnCompletion(fenceValue_, fenceEvent_);
			WaitForSingleObject(fenceEvent_, INFINITE);
		}

		// 4. 次回のためにリセット（PostDrawと同じ準備）
		hr = commandAllocator_->Reset();
		assert(SUCCEEDED(hr));
		hr = commandList_->Reset(commandAllocator_.Get(), nullptr);
		assert(SUCCEEDED(hr));
	}


	void DirectXCommon::ResizeBuffers(int32_t width, int32_t height) {
		// 同じサイズなら何もしない
		if (width == width_ && height == height_) return;
		if (width <= 0 || height <= 0) return;

		// ① GPU が今のフレームを使い終わるまで待つ
		//    WaitForGPU() は commandList_->Close() → Execute → Fence → Reset の順に処理するので
		//    コマンドリストが Open(記録中) でも呼べる
		WaitForGPU();

		// ② バックバッファの COM 参照を手放す（ResizeBuffers の前提条件）
		for (auto& buf : backBuffers_) {
			buf.Reset();
		}

		// ③ スワップチェーンのバッファをリサイズ
		//    第1引数 0 = バッファ数は既存を維持
		//    DXGI_FORMAT_UNKNOWN = フォーマットは既存を維持
		HRESULT hr = swapChain_->ResizeBuffers(
			0, static_cast<UINT>(width), static_cast<UINT>(height),
			DXGI_FORMAT_UNKNOWN, 0);
		assert(SUCCEEDED(hr));

		width_ = width;
		height_ = height;

		// ④ バックバッファを再取得して RTV を再作成（ヒープは使い回し）
		{
			const uint32_t stride =
				device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
			D3D12_CPU_DESCRIPTOR_HANDLE base = rtvHeap_->GetCPUDescriptorHandleForHeapStart();

			for (uint32_t i = 0; i < 2; ++i) {
				hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i]));
				assert(SUCCEEDED(hr));

				D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
				rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
				rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

				D3D12_CPU_DESCRIPTOR_HANDLE handle = base;
				handle.ptr += i * stride;
				device_->CreateRenderTargetView(backBuffers_[i].Get(), &rtvDesc, handle);
			}
		}

		// ⑤ 深度バッファを新サイズで再作成（DSV ヒープは使い回し）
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
			assert(SUCCEEDED(hr));

			D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
			dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
			device_->CreateDepthStencilView(
				depthStencilResource_.Get(), &dsvDesc,
				dsvHeap_->GetCPUDescriptorHandleForHeapStart());
		}

		// ⑥ オフスクリーン Surface を新サイズで再作成（各ヒープは使い回し）
		{
			surfaceResource_.Reset();

			D3D12_RESOURCE_DESC desc{};
			desc.Width = static_cast<UINT>(width_);
			desc.Height = static_cast<UINT>(height_);
			desc.MipLevels = 1;
			desc.DepthOrArraySize = 1;
			desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.SampleDesc.Count = 1;
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

			D3D12_HEAP_PROPERTIES heapProps{};
			heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

			D3D12_CLEAR_VALUE clearVal{};
			clearVal.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			clearVal.Color[0] = 0.1f; clearVal.Color[1] = 0.2f;
			clearVal.Color[2] = 0.3f; clearVal.Color[3] = 1.0f;

			hr = device_->CreateCommittedResource(
				&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clearVal,
				IID_PPV_ARGS(&surfaceResource_));
			assert(SUCCEEDED(hr));

			// RTV 再作成
			rtvHandleOffscreen_ = rtvHeapOffscreen_->GetCPUDescriptorHandleForHeapStart();
			D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
			rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
			device_->CreateRenderTargetView(surfaceResource_.Get(), &rtvDesc, rtvHandleOffscreen_);

			// SRV 再作成
			D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
			srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			srvDesc.Texture2D.MipLevels = 1;
			device_->CreateShaderResourceView(
				surfaceResource_.Get(), &srvDesc, GetSrvCPUHandle(srvIndexSurface_));
		}

		// ⑦ ビューポートとシザー矩形を新サイズに更新
		viewport_.Width = static_cast<FLOAT>(width_);
		viewport_.Height = static_cast<FLOAT>(height_);
		scissorRect_.right = width_;
		scissorRect_.bottom = height_;
	}

	uint32_t DirectXCommon::AllocateSrvIndex() {
		static uint32_t nextSrvIndex = 4;
		uint32_t index = nextSrvIndex++;
		assert(index < 128 && "SRVディスクリプタヒープの上限(128)を超えました！"); // 追加
		return index;
	}

	void DirectXCommon::CreateBufferSRV(
		ID3D12Resource* resource,
		uint32_t srvIndex,
		UINT numElements,
		UINT structureByteStride
	) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = DXGI_FORMAT_UNKNOWN;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		srvDesc.Buffer.FirstElement = 0;
		srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
		srvDesc.Buffer.NumElements = numElements;
		srvDesc.Buffer.StructureByteStride = structureByteStride;

		device_->CreateShaderResourceView(resource, &srvDesc, GetSrvCPUHandle(srvIndex));
	}

	Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateBufferResource(size_t sizeInBytes) {
		// 1. ヒーププロパティの設定
		D3D12_HEAP_PROPERTIES uploadHeapProperties{};
		uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

		// 2. リソースの設定
		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Width = sizeInBytes;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		// 3. リソースの生成
		Microsoft::WRL::ComPtr <ID3D12Resource> resource = nullptr;
		HRESULT hr = device_->CreateCommittedResource(
			&uploadHeapProperties,
			D3D12_HEAP_FLAG_NONE,
			&resourceDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			nullptr,
			IID_PPV_ARGS(&resource));

		assert(SUCCEEDED(hr));
		return resource;
	}

	Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateUAVBufferResource(size_t sizeInBytes) {
		D3D12_HEAP_PROPERTIES defaultHeapProperties{};
		defaultHeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT; // ★UPLOADではなくDEFAULT

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Width = sizeInBytes;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS; // ★UAVを許可するフラグ

		Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
		HRESULT hr = device_->CreateCommittedResource(
			&defaultHeapProperties,
			D3D12_HEAP_FLAG_NONE,
			&resourceDesc,
			D3D12_RESOURCE_STATE_COMMON,// ★初期状態
			nullptr,
			IID_PPV_ARGS(&resource));

		assert(SUCCEEDED(hr));
		return resource;
	}

	void DirectXCommon::CreateBufferUAV(ID3D12Resource* resource, uint32_t uavIndex, UINT numElements, UINT structureByteStride) {
		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
		uavDesc.Format = DXGI_FORMAT_UNKNOWN;
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
		uavDesc.Buffer.FirstElement = 0;
		uavDesc.Buffer.NumElements = numElements;
		uavDesc.Buffer.CounterOffsetInBytes = 0;
		uavDesc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
		uavDesc.Buffer.StructureByteStride = structureByteStride;

		// 第二引数(counter resource)は使わないのでnullptr
		device_->CreateUnorderedAccessView(resource, nullptr, &uavDesc, GetSrvCPUHandle(uavIndex));
	}

	void DirectXCommon::Finalize() {
		if (fenceEvent_) {
			CloseHandle(fenceEvent_);
			fenceEvent_ = nullptr;
		}
	}
	void DirectXCommon::Destroy() {
		if (instance) {
			delete instance;
			instance = nullptr;
		}
	}
}