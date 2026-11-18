#include "EffectPreview.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>

#include "EffectDrawer.h"
#include "EffectInstance.h"
#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"
#include "Graphics/GraphicsPipeline.h"

using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>EffectGrid.PS.hlsl の GridParams と同じ並び</summary>
		struct GridParams {
			Matrix4x4 inverseViewProjection;
			Matrix4x4 viewProjection;
			Vector3 cameraPosition;
			float showGrid;
			Vector3 background;
			float pad;
		};
		static_assert(sizeof(GridParams) == 160, "EffectGrid.PS.hlsl の GridParams と大きさが違います");

		/// <summary>深さの形式（PSO はゲームの深さと同じ形式で作られている）</summary>
		constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		/// <summary>色の絵を消す色。作ったときの ClearValue と同じにする（違うと DX12 の警告で止まる）。背景はグリッドの全画面で塗る</summary>
		constexpr std::array<float, 4> kClearColor = { 0.0f, 0.0f, 0.0f, 1.0f };
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;

		// ===== 描画先の絵を1枚作る =====
		void CreateTarget(ID3D12Device* device, GpuResource& target, DXGI_FORMAT format, int size, D3D12_RESOURCE_FLAGS flags,
			D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE& clear) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Width = static_cast<UINT64>(size);
			desc.Height = static_cast<UINT>(size);
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.Format = format;
			desc.SampleDesc.Count = 1;
			desc.Flags = flags;
			D3D12_HEAP_PROPERTIES heap{};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			EW_CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear, IID_PPV_ARGS(&resource)));
			target.Attach(std::move(resource), state);
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 作る =====
	EffectPreview::EffectPreview() = default;

	// ===== 壊す =====
	EffectPreview::~EffectPreview() { Release(); }

	// ===== 描画先を捨てる（GPU が使い終わってから） =====
	void EffectPreview::Release() {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		for (GpuResource* r : { &color_, &depth_, &display_ }) {
			if (*r) { dx->ReleaseAfterGpu(std::move(r->resource)); }
			r->Reset();
		}
		if (colorSrv_ != UINT32_MAX) { dx->FreeSrvIndex(colorSrv_); }
		if (displaySrv_ != UINT32_MAX) { dx->FreeSrvIndex(displaySrv_); }
		colorSrv_ = UINT32_MAX;
		displaySrv_ = UINT32_MAX;
		size_ = 0;
	}

	// ===== 大きさに合った描画先を用意する =====
	void EffectPreview::Ensure(int size) {
		if (size_ == size && color_) { return; }
		Release();
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();
		// --- 記述子の入れ物（色2枚・深さ1枚。初めの1回だけ） ---
		if (!rtvHeap_) {
			D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
			heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
			heapDesc.NumDescriptors = 2;
			EW_CHECK_HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvHeap_)));
			heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
			heapDesc.NumDescriptors = 1;
			EW_CHECK_HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&dsvHeap_)));
		}
		const UINT rtvStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

		// --- 絵を作る（HDR の色・画面の形式の色・深さ） ---
		D3D12_CLEAR_VALUE colorClear{};
		colorClear.Format = DirectXCommon::kSceneColorFormat;
		std::memcpy(colorClear.Color, kClearColor.data(), sizeof(kClearColor));
		CreateTarget(device, color_, DirectXCommon::kSceneColorFormat, size, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, colorClear);
		D3D12_CLEAR_VALUE displayClear = colorClear;
		displayClear.Format = DirectXCommon::kDisplayFormat;
		CreateTarget(device, display_, DirectXCommon::kDisplayFormat, size, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, displayClear);
		D3D12_CLEAR_VALUE depthClear{};
		depthClear.Format = kDepthFormat;
		depthClear.DepthStencil.Depth = 1.0f;
		CreateTarget(device, depth_, kDepthFormat, size, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
			D3D12_RESOURCE_STATE_DEPTH_WRITE, depthClear);

		// --- 描画先のビュー（RTV の入れ物の1つ目が HDR、2つ目が画面の形式） ---
		D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		device->CreateRenderTargetView(color_.Get(), nullptr, rtv);
		rtv.ptr += rtvStep;
		device->CreateRenderTargetView(display_.Get(), nullptr, rtv);
		device->CreateDepthStencilView(depth_.Get(), nullptr, dsvHeap_->GetCPUDescriptorHandleForHeapStart());

		// --- シェーダと ImGui から読むビュー ---
		auto makeSrv = [&](GpuResource& target, DXGI_FORMAT format) {
			const uint32_t index = dx->AllocateSrvIndex();
			D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
			srv.Format = format;
			srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			srv.Texture2D.MipLevels = 1;
			device->CreateShaderResourceView(target.Get(), &srv, dx->GetSrvCPUHandle(index));
			return index;
		};
		colorSrv_ = makeSrv(color_, DirectXCommon::kSceneColorFormat);
		displaySrv_ = makeSrv(display_, DirectXCommon::kDisplayFormat);
		size_ = size;
	}

	//=============================================================================
	// 絵を渡す
	//=============================================================================


	// ===== 仕上げた絵を PNG に書く =====
	bool EffectPreview::Capture(const std::wstring& path, std::string& error) {
		if (!display_) { error = "the preview has not been drawn yet"; return false; }
		return DirectXCommon::GetInstance()->CaptureTexture(display_, path, error);
	}

	// ===== ImGui に出す絵 =====
	D3D12_GPU_DESCRIPTOR_HANDLE EffectPreview::GetImage() const {
		if (displaySrv_ == UINT32_MAX) { return D3D12_GPU_DESCRIPTOR_HANDLE{ 0 }; }
		return DirectXCommon::GetInstance()->GetSrvGPUHandle(displaySrv_);
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== エフェクトだけを自分の絵に描いて仕上げる =====
	void EffectPreview::Render(int size, const View& view, const std::vector<const EffectInstance*>& instances, const std::vector<bool>* hiddenNodes,
		bool grid, float background, EffectDrawer& drawer) {
		size = (std::clamp)(size, 64, 2048);
		Ensure(size);
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();

		// --- カメラ: target のまわりを回る ---
		const Vector3 rotation = { view.pitchDegrees * kDegToRad, view.yawDegrees * kDegToRad, 0.0f };
		Matrix4x4 cameraWorld = MyMath::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, rotation, { 0.0f, 0.0f, 0.0f });
		// 行ベクトルの流儀なので、回した行列の3行目が前。target から前の逆へ distance 下がった所に置き、4行目（位置）に書く
		const Vector3 forward = { cameraWorld.m[2][0], cameraWorld.m[2][1], cameraWorld.m[2][2] };
		const Vector3 position = view.target - forward * view.distance;
		cameraWorld.m[3][0] = position.x;
		cameraWorld.m[3][1] = position.y;
		cameraWorld.m[3][2] = position.z;
		const Matrix4x4 viewMatrix = MyMath::Inverse(cameraWorld);
		const Matrix4x4 projection = MyMath::MakePerspectiveFovMatrix(view.fovDegrees * kDegToRad, 1.0f, 0.05f, 500.0f);
		const EffectCamera camera = EffectCamera::FromMatrices(viewMatrix, projection);

		// --- HDR の絵と深さへ描く ---
		BarrierBatch barriers;
		barriers.Transition(color_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);
		const D3D12_CPU_DESCRIPTOR_HANDLE colorRtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		const D3D12_CPU_DESCRIPTOR_HANDLE dsv = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
		commandList->OMSetRenderTargets(1, &colorRtv, false, &dsv);
		dx->SetRenderTargetFormat(DirectXCommon::kSceneColorFormat);
		commandList->ClearRenderTargetView(colorRtv, kClearColor.data(), 0, nullptr);
		commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, size, size };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);

		// --- 背景と床（全画面の三角形1枚。床の深さも書く） ---
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		if (ID3D12RootSignature* rootSignature = pipelines->GetRootSignature("EffectGrid")) {
			GridParams p{};
			p.viewProjection = camera.viewProjection;
			p.inverseViewProjection = MyMath::Inverse(camera.viewProjection);
			p.cameraPosition = camera.position;
			p.showGrid = grid ? 1.0f : 0.0f;
			// 背景の明るさ（見た目どおりの 0〜1）を線形に
			const float b = std::pow((std::clamp)(background, 0.0f, 1.0f), 2.2f);
			p.background = { b, b, b * 1.05f };
			const auto upload = dx->AllocateUpload(sizeof(p));
			std::memcpy(upload.cpu, &p, sizeof(p));
			commandList->SetGraphicsRootSignature(rootSignature);
			commandList->SetPipelineState(pipelines->GetPipelineState("EffectGrid", BlendMode::kNone));
			commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			commandList->SetGraphicsRootConstantBufferView(0, upload.gpu);
			commandList->DrawInstanced(3, 1, 0, 0);
		}

		// --- エフェクト ---
		lastDrawn_ = drawer.Draw(instances, camera, hiddenNodes);

		// --- 仕上げ: ゲームと同じ決まり（PostProcess の既定）で、画面の形式の絵へ ---
		barriers.Transition(color_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		barriers.Transition(display_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);
		HdrSettings settings;
		settings.tonemap = HdrSettings::Tonemap::kAces;
		settings.encodeSrgb = true;
		settings.bloom = true;
		D3D12_CPU_DESCRIPTOR_HANDLE displayRtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		displayRtv.ptr += dx->GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		// パイプラインは a（不透明度）を書かない（RGB だけ）。消して a = 1 にしておかないと、ImGui に出したとき透けて見えない
		commandList->ClearRenderTargetView(displayRtv, kClearColor.data(), 0, nullptr);
		post_.ResolveTo(settings, dx->GetSrvGPUHandle(colorSrv_), size, size, displayRtv, size, size);
		barriers.Transition(display_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		barriers.Flush(commandList);
	}
}
