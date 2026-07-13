#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
#include <dxgidebug.h>
#include <wrl.h>
#include <vector>
#include <cstdint>

// リンクするライブラリ
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

namespace EwanEngine {
	struct D3DResourceLeakChecker {
		~D3DResourceLeakChecker() {
			Microsoft::WRL::ComPtr<IDXGIDebug1> debug;
			if (SUCCEEDED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&debug)))) {
				debug->ReportLiveObjects(DXGI_DEBUG_ALL, DXGI_DEBUG_RLO_ALL);
				debug->ReportLiveObjects(DXGI_DEBUG_APP, DXGI_DEBUG_RLO_ALL);
				debug->ReportLiveObjects(DXGI_DEBUG_D3D12, DXGI_DEBUG_RLO_ALL);
			}
		}
	};

	class DirectXCommon {
	public:

		static DirectXCommon* GetInstance();

		// 初期化と終了
		void Initialize(int32_t width, int32_t height);
		void Finalize(); // フェンスイベントの解放など
		static void Destroy();

		// 描画前後の定型処理
		void PreDraw();
		void PostDraw();

		void WaitForGPU();

		// ウィンドウリサイズ時にスワップチェーン・各バッファを再構築する
		// WinApp::IsSizeDirty() が true のタイミングでメインループから呼ぶ
		void ResizeBuffers(int32_t width, int32_t height);

		uint32_t AllocateSrvIndex();

		void CreateBufferSRV(
			ID3D12Resource* resource,
			uint32_t srvIndex,
			UINT numElements,
			UINT structureByteStride
		);

		Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(size_t sizeInBytes);

		Microsoft::WRL::ComPtr<ID3D12Resource> CreateUAVBufferResource(size_t sizeInBytes);
		void CreateBufferUAV(ID3D12Resource* resource, uint32_t uavIndex, UINT numElements, UINT structureByteStride);

		// 各種Getter（他のクラスがリソースを作る時に使う）
		Microsoft::WRL::ComPtr<ID3D12Device> GetDevice() const { return device_.Get(); }
		ID3D12GraphicsCommandList* GetCommandList() const { return commandList_.Get(); }
		size_t GetBackBufferCount() const { return backBuffers_.size(); }

		D3D12_CPU_DESCRIPTOR_HANDLE GetRTVHandle() const {
			uint32_t index = swapChain_->GetCurrentBackBufferIndex();
			D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
			uint32_t descriptorSize = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
			handle.ptr += (index * descriptorSize);
			return handle;
		}

		// DSVのCPUディスクリプタハンドルを取得（DepthStencilView用）
		D3D12_CPU_DESCRIPTOR_HANDLE GetDSVHandle() const {
			return dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		}

		// レンダーターゲット（バックバッファ）の設定情報を取得（PSO作成時に使用）
		const D3D12_RESOURCE_DESC GetBackBufferDesc() const {
			return backBuffers_[0]->GetDesc();
		}

		ID3D12DescriptorHeap* GetSrvHeap() const { return srvDescriptorHeap.Get(); }
		Microsoft::WRL::ComPtr<ID3D12CommandQueue> GetCommandQueue() const { return commandQueue_; }

		// ハンドル取得を楽にするヘルパー関数
		D3D12_CPU_DESCRIPTOR_HANDLE GetSrvCPUHandle(uint32_t index) const;
		D3D12_GPU_DESCRIPTOR_HANDLE GetSrvGPUHandle(uint32_t index) const;

		// オフスクリーンリソースの初期化
		void InitializeOffscreen();

		// オフスクリーンへの描画開始・終了
		void PreDrawToOffscreen();
		void PostDrawToOffscreen();

		// SRV（テクスチャ）としてのGPUハンドルを取得
		D3D12_GPU_DESCRIPTOR_HANDLE GetSurfaceSRV() const { return GetSrvGPUHandle(srvIndexSurface_); }

		// 現在の描画解像度
		int32_t GetWidth()  const { return width_; }
		int32_t GetHeight() const { return height_; }

	private:
		// 内部初期化処理の分割
		void InitializeDXGIDevice();
		void InitializeCommand();
		void InitializeSwapChain();
		void InitializeRenderTargets();
		void InitializeDepthStencil();
		void InitializeFence();

		// Direct3D関連
		Microsoft::WRL::ComPtr<ID3D12Device> device_;
		Microsoft::WRL::ComPtr<IDXGIFactory7> dxgiFactory_;

		// コマンド関連
		Microsoft::WRL::ComPtr<ID3D12CommandQueue> commandQueue_;
		Microsoft::WRL::ComPtr<ID3D12CommandAllocator> commandAllocator_;
		Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList_;

		// スワップチェーンとバックバッファ
		Microsoft::WRL::ComPtr<IDXGISwapChain4> swapChain_;
		std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> backBuffers_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;

		// 深度バッファ
		Microsoft::WRL::ComPtr<ID3D12Resource> depthStencilResource_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;

		// SRV用デスクリプタヒープ
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap;
		uint32_t descriptorSizeSRV;

		// 水面エフェクト用オフスクリーンRenderTarget
		Microsoft::WRL::ComPtr<ID3D12Resource> surfaceResource_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeapOffscreen_; // Surface専用のRTVヒープ
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandleOffscreen_{};

		// シェーダーに渡すためのSRVインデックス（srvDescriptorHeapの何番目か）
		uint32_t srvIndexSurface_ = 3;

		// 同期オブジェクト
		Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
		uint64_t fenceValue_ = 0;
		HANDLE fenceEvent_ = nullptr;

		// 画面サイズ・ビューポート
		int32_t width_ = 0;
		int32_t height_ = 0;
		D3D12_VIEWPORT viewport_{};
		D3D12_RECT scissorRect_{};

		DirectXCommon() = default;
		~DirectXCommon() = default;
		DirectXCommon(const DirectXCommon&) = delete;
		DirectXCommon& operator=(const DirectXCommon&) = delete;

		static DirectXCommon* instance;
	};
}