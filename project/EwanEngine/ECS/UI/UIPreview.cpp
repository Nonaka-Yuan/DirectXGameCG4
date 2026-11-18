#include "UIPreview.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "UISystem.h"
#include "UILayout.h"
#include "2D/Sprite.h"
#include "Base/AssetPath.h"
#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"
#include "Graphics/TextureManager.h"

using MyMath::Vector2;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 定数
		//=============================================================================


		/// <summary>キャンバスの外の色。作ったときの ClearValue と同じにする（違うと DX12 の警告で止まる）</summary>
		constexpr std::array<float, 4> kClearColor = { 0.07f, 0.07f, 0.08f, 1.0f };
	}

	//=============================================================================
	// 作る・壊す・描き先
	//=============================================================================


	// ===== 作る =====
	UIPreview::UIPreview() = default;

	// ===== 壊す（GPU の物は GPU が読み終えてから捨てる） =====
	UIPreview::~UIPreview() {
		Release();
		if (background_) { DirectXCommon::GetInstance()->DeferDelete(std::move(background_)); }
	}

	// ===== 描き先を手放す =====
	void UIPreview::Release() {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		if (target_) { dx->ReleaseAfterGpu(std::move(target_.resource)); }
		target_.Reset();
		if (srv_ != UINT32_MAX) { dx->FreeSrvIndex(srv_); }
		srv_ = UINT32_MAX;
		width_ = 0;
		height_ = 0;
	}

	// ===== この大きさの描き先を用意する =====
	void UIPreview::Ensure(int width, int height) {
		if (width_ == width && height_ == height && target_) { return; }
		Release();
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();

		// --- RTV の入れ物（初めの1回だけ） ---
		if (!rtvHeap_) {
			D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
			heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
			heapDesc.NumDescriptors = 1;
			EW_CHECK_HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvHeap_)));
		}

		// --- 描き先の絵と RTV ---
		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Width = static_cast<UINT64>(width);
		desc.Height = static_cast<UINT>(height);
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.Format = DirectXCommon::kDisplayFormat;
		desc.SampleDesc.Count = 1;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_CLEAR_VALUE clear{};
		clear.Format = DirectXCommon::kDisplayFormat;
		std::memcpy(clear.Color, kClearColor.data(), sizeof(kClearColor));
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		EW_CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&resource)));
		target_.Attach(std::move(resource), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		device->CreateRenderTargetView(target_.Get(), nullptr, rtvHeap_->GetCPUDescriptorHandleForHeapStart());

		// --- ImGui に渡す SRV ---
		srv_ = dx->AllocateSrvIndex();
		D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
		srv.Format = DirectXCommon::kDisplayFormat;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(target_.Get(), &srv, dx->GetSrvCPUHandle(srv_));
		width_ = width;
		height_ = height;
	}

	//=============================================================================
	// 描く
	//=============================================================================


	// ===== 背景と UI を描き先に描く =====
	void UIPreview::Render(UISystem* ui, World& world, const Params& params) {
		const int width = (std::clamp)(params.width, 16, 4096);
		const int height = (std::clamp)(params.height, 16, 4096);
		Ensure(width, height);
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();

		// --- 描き先を切り替えて消す（読む形 → 描く形） ---
		BarrierBatch barriers;
		barriers.Transition(target_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);
		const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList->OMSetRenderTargets(1, &rtv, false, nullptr);
		dx->SetRenderTargetFormat(DirectXCommon::kDisplayFormat);
		// パイプラインは a を書かない。不透明の色で消しておく（ImGui に出したとき透けないように）
		commandList->ClearRenderTargetView(rtv, kClearColor.data(), 0, nullptr);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, width, height };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);

		Sprite::SetTargetSize(static_cast<float>(width), static_cast<float>(height));
		Sprite::PreDraw();

		// --- キャンバス（根の四角）に背景を敷く ---
		if (!background_) {
			whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			background_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
		}
		Sprite& back = *background_;
		back.SetAnchorPoint({ 0.0f, 0.0f });
		back.SetPosition(params.origin);
		back.SetSize({ params.rootWidth * params.scale, UILayout::kReferenceHeight * params.scale });
		back.SetTexBase({ 0.0f, 0.0f });
		back.SetTexSize({ 1.0f, 1.0f });
		if (params.background == Background::Game) {
			// ゲームの最後の絵（前のフレーム。今は ImGui が読む形になっている）を敷く。縦横比が違えば真ん中を切り抜く（潰さない）
			const float gameAspect = static_cast<float>(dx->GetWidth()) / (std::max)(1.0f, static_cast<float>(dx->GetHeight()));
			const float canvasAspect = params.rootWidth / UILayout::kReferenceHeight;
			if (canvasAspect < gameAspect) {
				const float u = canvasAspect / gameAspect;
				back.SetTexBase({ (1.0f - u) * 0.5f, 0.0f });
				back.SetTexSize({ u, 1.0f });
			} else {
				const float v = gameAspect / canvasAspect;
				back.SetTexBase({ 0.0f, (1.0f - v) * 0.5f });
				back.SetTexSize({ 1.0f, v });
			}
			back.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
			back.Update();
			back.DrawSrv(dx->GetPostEffectSRV());
		} else {
			back.SetColor(params.color);
			back.Update();
			back.Draw(whiteTexture_);
		}

		// --- UI（ゲームと同じ DrawTo） ---
		if (ui) { ui->DrawTo(world, { params.origin, params.scale, params.rootWidth }); }

		// --- 終える（描く形 → ImGui が読む形） ---
		Sprite::PostDraw();
		Sprite::SetTargetSize(0.0f, 0.0f);
		barriers.Transition(target_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		barriers.Flush(commandList);
	}

	//=============================================================================
	// 描いた絵を渡す
	//=============================================================================


	// ===== ImGui に出す絵 =====
	D3D12_GPU_DESCRIPTOR_HANDLE UIPreview::GetImage() const {
		if (srv_ == UINT32_MAX) { return D3D12_GPU_DESCRIPTOR_HANDLE{ 0 }; }
		return DirectXCommon::GetInstance()->GetSrvGPUHandle(srv_);
	}

	// ===== 描いた絵を PNG に書く =====
	bool UIPreview::Capture(const std::wstring& path, std::string& error) {
		if (!target_) { error = "the UI panel has not been drawn yet"; return false; }
		return DirectXCommon::GetInstance()->CaptureTexture(target_, path, error);
	}
}
