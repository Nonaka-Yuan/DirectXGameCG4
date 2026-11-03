#include "HdrPostProcess.h"
#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"
#include "Graphics/GraphicsPipeline.h"
#include <algorithm>
#include <cstring>

namespace EwanEngine {

	namespace {
		/// <summary>BloomDownsample.PS.hlsl の BloomParams と同じ並び</summary>
		struct DownsampleParams {
			float texelSize[2];
			float threshold;
			float knee;
			int32_t prefilter;
			float pad[3];
		};
		/// <summary>BloomUpsample.PS.hlsl の UpsampleParams と同じ並び</summary>
		struct UpsampleParams {
			float texelSize[2];
			float radius;
			float pad;
		};
		/// <summary>Tonemap.PS.hlsl の TonemapParams と同じ並び</summary>
		struct TonemapParams {
			float exposure;
			float bloomIntensity;
			int32_t tonemap;
			int32_t flags;
		};
		constexpr int32_t kFlagSrgb = 1;
		constexpr int32_t kFlagGrayscale = 2;
	}

	HdrPostProcess* HdrPostProcess::GetInstance() {
		static HdrPostProcess instance;
		return &instance;
	}

	HdrPostProcess::~HdrPostProcess() {
		// エンジンの1つは Finalize で片付け済み（levelCount_ が 0）。別に作った物は GPU が使い終わってから捨てる
		if (levelCount_ > 0) { ReleaseLevels(); }
	}

	void HdrPostProcess::ReleaseLevels() {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		for (Level& level : levels_) {
			if (level.texture) { dx->ReleaseAfterGpu(std::move(level.texture.resource)); }
			level.texture.Reset();
			if (level.srvIndex != UINT32_MAX) { dx->FreeSrvIndex(level.srvIndex); }
			level.srvIndex = UINT32_MAX;
		}
		levelCount_ = 0;
		builtWidth_ = 0;
		builtHeight_ = 0;
	}

	void HdrPostProcess::EnsureLevels(int width, int height) {
		if (levelCount_ > 0 && builtWidth_ == width && builtHeight_ == height) { return; }
		ReleaseLevels();
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();
		if (!rtvHeap_) {
			D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
			heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
			heapDesc.NumDescriptors = kMaxLevels;
			EW_CHECK_HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvHeap_)));
		}
		const UINT rtvSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

		// 半分ずつ縮める。小さくなりすぎたら止める（にじみの広がりは段の数で決まる）
		int w = width;
		int h = height;
		for (int i = 0; i < kMaxLevels; ++i) {
			w = (std::max)(w / 2, 1);
			h = (std::max)(h / 2, 1);
			if (i > 0 && (w < 8 || h < 8)) { break; }
			Level& level = levels_[i];
			level.width = w;
			level.height = h;

			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Width = static_cast<UINT64>(w);
			desc.Height = static_cast<UINT>(h);
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.Format = DirectXCommon::kSceneColorFormat;
			desc.SampleDesc.Count = 1;
			desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
			D3D12_HEAP_PROPERTIES heap{};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			EW_CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&resource)));
			level.texture.Attach(std::move(resource), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

			level.rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
			level.rtv.ptr += static_cast<SIZE_T>(rtvSize) * i;
			D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
			rtvDesc.Format = DirectXCommon::kSceneColorFormat;
			rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
			device->CreateRenderTargetView(level.texture.Get(), &rtvDesc, level.rtv);

			level.srvIndex = dx->AllocateSrvIndex();
			D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
			srvDesc.Format = DirectXCommon::kSceneColorFormat;
			srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			srvDesc.Texture2D.MipLevels = 1;
			device->CreateShaderResourceView(level.texture.Get(), &srvDesc, dx->GetSrvCPUHandle(level.srvIndex));
			levelCount_ = i + 1;
		}
		builtWidth_ = width;
		builtHeight_ = height;
	}

	void HdrPostProcess::DrawPass(const char* pipeline, bool additive, Level& target, D3D12_GPU_DESCRIPTOR_HANDLE src,
		const void* params, size_t paramsSize) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		BarrierBatch barriers;
		barriers.Transition(target.texture, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);

		commandList->OMSetRenderTargets(1, &target.rtv, false, nullptr);
		dx->SetRenderTargetFormat(DirectXCommon::kSceneColorFormat);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(target.width), static_cast<float>(target.height), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, target.width, target.height };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);

		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		commandList->SetGraphicsRootSignature(pipelines->GetRootSignature(pipeline));
		commandList->SetPipelineState(pipelines->GetPipelineState(pipeline, additive ? BlendMode::kAdd : BlendMode::kNone));
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->SetGraphicsRootDescriptorTable(0, src);
		const auto upload = dx->AllocateUpload(paramsSize);
		std::memcpy(upload.cpu, params, paramsSize);
		commandList->SetGraphicsRootConstantBufferView(1, upload.gpu);
		commandList->DrawInstanced(3, 1, 0, 0);

		// 次の段がテクスチャとして読む
		barriers.Transition(target.texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		barriers.Flush(commandList);
	}

	D3D12_GPU_DESCRIPTOR_HANDLE HdrPostProcess::BuildBloom(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, int width, int height, float& outIntensity) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		outIntensity = 0.0f;
		// にじみなしのときは何か有効な物を渡す（強さ 0）
		if (!settings.bloom || settings.bloomIntensity <= 0.0f) { return src; }

		// --- 明るい所を取り出して縮め、小さいほうから足し戻す ---
		EnsureLevels(width, height);
		for (int i = 0; i < levelCount_; ++i) {
			const bool first = i == 0;
			const float srcW = first ? static_cast<float>(width) : static_cast<float>(levels_[i - 1].width);
			const float srcH = first ? static_cast<float>(height) : static_cast<float>(levels_[i - 1].height);
			DownsampleParams p{};
			p.texelSize[0] = 1.0f / srcW;
			p.texelSize[1] = 1.0f / srcH;
			// 露出を掛けた後の明るさで「明るい所」を決める（露出を上げたらにじむ所も増える）
			p.threshold = settings.bloomThreshold / (std::max)(settings.exposure, 1e-4f);
			p.knee = settings.bloomKnee / (std::max)(settings.exposure, 1e-4f);
			p.prefilter = first ? 1 : 0;
			const D3D12_GPU_DESCRIPTOR_HANDLE from = first ? src : dx->GetSrvGPUHandle(levels_[i - 1].srvIndex);
			DrawPass("BloomDownsample", false, levels_[i], from, &p, sizeof(p));
		}
		for (int i = levelCount_ - 2; i >= 0; --i) {
			UpsampleParams p{};
			p.texelSize[0] = 1.0f / static_cast<float>(levels_[i + 1].width);
			p.texelSize[1] = 1.0f / static_cast<float>(levels_[i + 1].height);
			p.radius = settings.bloomRadius;
			DrawPass("BloomUpsample", true, levels_[i], dx->GetSrvGPUHandle(levels_[i + 1].srvIndex), &p, sizeof(p));
		}
		// 段の数だけ足し合わせているので、段の数で割ってから強さを掛ける
		outIntensity = settings.bloomIntensity / static_cast<float>(levelCount_);
		return dx->GetSrvGPUHandle(levels_[0].srvIndex);
	}

	void HdrPostProcess::DrawTonemap(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, D3D12_GPU_DESCRIPTOR_HANDLE bloom, float bloomIntensity, bool grayscale) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("Tonemap"));
		commandList->SetPipelineState(pipelines->GetPipelineState("Tonemap", BlendMode::kNone));
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->SetGraphicsRootDescriptorTable(0, src);
		commandList->SetGraphicsRootDescriptorTable(1, bloom);
		TonemapParams p{};
		p.exposure = settings.exposure;
		p.bloomIntensity = bloomIntensity;
		p.tonemap = static_cast<int32_t>(settings.tonemap);
		p.flags = (settings.encodeSrgb ? kFlagSrgb : 0) | (grayscale ? kFlagGrayscale : 0);
		const auto upload = dx->AllocateUpload(sizeof(p));
		std::memcpy(upload.cpu, &p, sizeof(p));
		commandList->SetGraphicsRootConstantBufferView(2, upload.gpu);
		commandList->DrawInstanced(3, 1, 0, 0);
	}

	void HdrPostProcess::Resolve(bool grayscale) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		const HdrSettings settings = settings_;
		settings_ = HdrSettings{}; // 次のフレームは、また受け取らなければ既定

		float bloomIntensity = 0.0f;
		const D3D12_GPU_DESCRIPTOR_HANDLE bloom = BuildBloom(settings, dx->GetSurfaceSRV(), dx->GetWidth(), dx->GetHeight(), bloomIntensity);

		// --- トーンマップ: 画面の絵へ（PreDrawToPostEffect で描画先・画面いっぱいのビューポートに戻る） ---
		dx->PreDrawToPostEffect();
		DrawTonemap(settings, dx->GetSurfaceSRV(), bloom, bloomIntensity, grayscale);
	}

	void HdrPostProcess::ResolveTo(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, int srcWidth, int srcHeight,
		D3D12_CPU_DESCRIPTOR_HANDLE dst, int dstWidth, int dstHeight) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		float bloomIntensity = 0.0f;
		const D3D12_GPU_DESCRIPTOR_HANDLE bloom = BuildBloom(settings, src, srcWidth, srcHeight, bloomIntensity);

		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		commandList->OMSetRenderTargets(1, &dst, false, nullptr);
		dx->SetRenderTargetFormat(DirectXCommon::kDisplayFormat);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(dstWidth), static_cast<float>(dstHeight), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, dstWidth, dstHeight };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);
		DrawTonemap(settings, src, bloom, bloomIntensity, false);
	}

	void HdrPostProcess::Finalize() {
		// 片付けは GPU の完了を待った後
		for (Level& level : levels_) { level.texture.Reset(); level.srvIndex = UINT32_MAX; }
		levelCount_ = 0;
		rtvHeap_.Reset();
	}
}
