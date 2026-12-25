#include "RenderTexture.h"

#include <utility>

#include "Base/GraphicsDevice.h"
#include "Base/GpuCheck.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== 描画先にできる 2D の絵を1枚作る =====
		void CreateTarget(GpuResource& target, int width, int height, D3D12_RESOURCE_FLAGS flags,
			D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE& clear) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Width = static_cast<UINT64>(width);
			desc.Height = static_cast<UINT>(height);
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.Format = clear.Format;
			desc.SampleDesc.Count = 1;
			desc.Flags = flags;
			D3D12_HEAP_PROPERTIES heap{};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			EW_CHECK_HR(GraphicsDevice::GetInstance()->GetDevice()->CreateCommittedResource(
				&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear, IID_PPV_ARGS(&resource)));
			target.Attach(std::move(resource), state);
		}

		// ===== ビュー1つぶんの置き場を作る =====
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> CreateViewHeap(D3D12_DESCRIPTOR_HEAP_TYPE type) {
			D3D12_DESCRIPTOR_HEAP_DESC desc{};
			desc.Type = type;
			desc.NumDescriptors = 1;
			Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap;
			EW_CHECK_HR(GraphicsDevice::GetInstance()->GetDevice()->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)));
			return heap;
		}
	}

	//=============================================================================
	// 深度
	//=============================================================================


	// ===== 作る =====
	void DepthTexture::Create(int width, int height) {
		Release();
		D3D12_CLEAR_VALUE clear{};
		clear.Format = kDepthFormat;
		clear.DepthStencil.Depth = 1.0f;
		CreateTarget(texture_, width, height, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE, clear);
		dsvHeap_ = CreateViewHeap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
		GraphicsDevice::GetInstance()->GetDevice()->CreateDepthStencilView(texture_.Get(), nullptr, GetDsv());
	}

	// ===== GPU の後で捨てる =====
	void DepthTexture::Release() {
		// 空なら GraphicsDevice に触らない（プログラムの最後に、GraphicsDevice より後で壊れることがある）
		if (!texture_) { return; }
		GraphicsDevice::GetInstance()->ReleaseAfterGpu(std::move(texture_.resource));
		texture_.Reset();
		dsvHeap_.Reset();
	}

	//=============================================================================
	// 描画先にもテクスチャにもなる絵: 作る・捨てる
	//=============================================================================


	// ===== 作る =====
	void RenderTexture::Create(int width, int height, DXGI_FORMAT format, const std::array<float, 4>& clearColor) {
		Release();
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		width_ = width;
		height_ = height;
		format_ = format;
		clearColor_ = clearColor;

		// --- 絵と RTV ---
		D3D12_CLEAR_VALUE clear{};
		clear.Format = format;
		for (size_t i = 0; i < clearColor.size(); ++i) { clear.Color[i] = clearColor[i]; }
		CreateTarget(texture_, width, height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, clear);
		rtvHeap_ = CreateViewHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		dx->GetDevice()->CreateRenderTargetView(texture_.Get(), nullptr, GetRtv());

		// --- シェーダと ImGui から読む SRV ---
		srvIndex_ = dx->AllocateSrvIndex();
		D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
		srv.Format = format;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = 1;
		dx->GetDevice()->CreateShaderResourceView(texture_.Get(), &srv, dx->GetSrvCPUHandle(srvIndex_));
	}

	// ===== GPU の後で捨てる =====
	void RenderTexture::Release() {
		// 空なら GraphicsDevice に触らない（プログラムの最後に、GraphicsDevice より後で壊れることがある）
		if (!texture_) { return; }
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		dx->ReleaseAfterGpu(std::move(texture_.resource));
		texture_.Reset();
		dx->FreeSrvIndex(srvIndex_);
		srvIndex_ = UINT32_MAX;
		rtvHeap_.Reset(); // RTV は CPU 側の物で、命令を積んだ時点で写されている。待たずに捨ててよい
		width_ = 0;
		height_ = 0;
	}

	//=============================================================================
	// 描画先にもテクスチャにもなる絵: 描く
	//=============================================================================


	// ===== 描き始める（描画先にして消す） =====
	void RenderTexture::BeginDraw(const DepthTexture* depth) {
		ID3D12GraphicsCommandList* commandList = GraphicsDevice::GetInstance()->GetCommandList();
		TransitionNow(commandList, texture_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		Bind(depth);
		commandList->ClearRenderTargetView(GetRtv(), clearColor_.data(), 0, nullptr);
		if (depth) { commandList->ClearDepthStencilView(depth->GetDsv(), D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr); }
	}

	// ===== 描画先にする（消さない） =====
	void RenderTexture::Bind(const DepthTexture* depth) {
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		const D3D12_CPU_DESCRIPTOR_HANDLE rtv = GetRtv();
		if (depth) {
			const D3D12_CPU_DESCRIPTOR_HANDLE dsv = depth->GetDsv();
			commandList->OMSetRenderTargets(1, &rtv, false, &dsv);
		} else {
			commandList->OMSetRenderTargets(1, &rtv, false, nullptr);
		}
		// PSO は描画先の形式で選ばれる（GraphicsPipeline）
		dx->SetRenderTargetFormat(format_);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, width_, height_ };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);
	}

	// ===== 描き終える =====
	void RenderTexture::EndDraw() {
		TransitionNow(GraphicsDevice::GetInstance()->GetCommandList(), texture_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	// ===== 読むためのハンドル =====
	D3D12_GPU_DESCRIPTOR_HANDLE RenderTexture::GetSrv() const {
		if (srvIndex_ == UINT32_MAX) { return D3D12_GPU_DESCRIPTOR_HANDLE{ 0 }; }
		return GraphicsDevice::GetInstance()->GetSrvGPUHandle(srvIndex_);
	}
}
