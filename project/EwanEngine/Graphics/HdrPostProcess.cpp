#include "HdrPostProcess.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"
#include "Graphics/GraphicsPipeline.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具（シェーダに渡す形と色の行列）
	//=============================================================================


	namespace {
		/// <summary>BloomDownsample.PS.hlsl の BloomParams と同じ並び</summary>
		struct DownsampleParams {
			std::array<float, 2> texelSize;
			float threshold;
			float knee;
			int32_t prefilter;
			std::array<float, 3> pad;
		};
		/// <summary>BloomUpsample.PS.hlsl の UpsampleParams と同じ並び</summary>
		struct UpsampleParams {
			std::array<float, 2> texelSize;
			float radius;
			float pad;
		};
		/// <summary>Tonemap.PS.hlsl の TonemapParams と同じ並び</summary>
		struct TonemapParams {
			float exposure;
			float bloomIntensity;
			int32_t tonemap;
			int32_t flags;
			/// <summary>色温度・色味・フィルタをまとめた 3x3（行ごと。w は使わない）</summary>
			std::array<std::array<float, 4>, 3> grading;
			float contrast;
			float saturation;
			float chromaticAberration;
			float radialBlur;
			std::array<float, 2> radialCenter;
			float aspect;
			float grainIntensity;
			std::array<float, 3> vignetteColor;
			float vignetteIntensity;
			float vignetteSmoothness;
			float grainSize;
			float grainSeed;
			float flashIntensity;
			std::array<float, 3> flashColor;
			float pad;
		};
		static_assert(sizeof(TonemapParams) == 144, "Tonemap.PS.hlsl の TonemapParams と同じ大きさにする");
		constexpr int32_t kFlagSrgb = 1;
		constexpr int32_t kFlagGrayscale = 2;

		using Mat3 = std::array<std::array<float, 3>, 3>;

		// ===== 3x3 の行列を掛ける =====
		Mat3 Mul(const Mat3& a, const Mat3& b) {
			Mat3 r{};
			for (int i = 0; i < 3; ++i) {
				for (int j = 0; j < 3; ++j) {
					for (int k = 0; k < 3; ++k) { r[i][j] += a[i][k] * b[k][j]; }
				}
			}
			return r;
		}

		// ===== 色温度・色味・フィルタの行列を作る =====
		/// <summary>
		/// 色温度・色味・フィルタを1つの 3x3 にまとめる（線形の RGB に掛ける）。
		/// </summary>
		/// <remarks>
		/// 白の基準（D65）を、色温度で黄〜青の線の上へ、色味で緑〜赤紫へずらし、目の錐体の応答（LMS）の空間で
		/// 「ずらした白」が白に見えるように各成分を割る（Unity の White Balance と同じ考え方。式も同じ）。
		/// temperature を上げると、白の基準が青へ寄る＝絵は暖色に見える。
		/// </remarks>
		Mat3 GradingMatrix(const HdrSettings& s) {
			// 色温度も色味も 0 なら、行列の行き来の誤差も入れない（効果なしの絵を1ビットも変えない）
			if (s.temperature == 0.0f && s.tint == 0.0f) {
				Mat3 m{};
				for (int i = 0; i < 3; ++i) { m[i][i] = s.filter[i]; }
				return m;
			}
			static constexpr Mat3 kLinToLms = { {
				{ 3.90405e-1f, 5.49941e-1f, 8.92632e-3f },
				{ 7.08416e-2f, 9.63172e-1f, 1.35775e-3f },
				{ 2.31082e-2f, 1.28021e-1f, 9.36245e-1f } } };
			static constexpr Mat3 kLmsToLin = { {
				{ 2.85847e+0f, -1.62879e+0f, -2.48910e-2f },
				{ -2.10182e-1f, 1.15820e+0f, 3.24281e-4f },
				{ -4.18120e-2f, -1.18169e-1f, 1.06867e+0f } } };
			// --- ずらした白の色度（x, y）を出す ---
			const float t1 = s.temperature * (100.0f / 65.0f);
			const float t2 = s.tint * (100.0f / 65.0f);
			const float x = 0.31271f - t1 * (t1 < 0.0f ? 0.1f : 0.05f);
			const float standardY = 2.87f * x - 3.0f * x * x - 0.27509507f;
			const float y = standardY + t2 * 0.05f;
			// --- 白（D65）とずらした白を LMS にして、成分ごとの割り算の行列にする ---
			// 白（D65）の LMS
			const std::array<float, 3> w1 = { 0.949237f, 1.03542f, 1.08728f };
			const float X = x / y;
			const float Y = 1.0f;
			const float Z = (1.0f - x - y) / y;
			const std::array<float, 3> lms = {
				0.7328f * X + 0.4296f * Y - 0.1624f * Z,
				-0.7036f * X + 1.6975f * Y + 0.0061f * Z,
				0.0030f * X + 0.0136f * Y + 0.9834f * Z,
			};
			Mat3 balance{};
			for (int i = 0; i < 3; ++i) { balance[i][i] = w1[i] / lms[i]; }
			// --- 線形 RGB → LMS → 割る → 線形 RGB をまとめ、最後にフィルタを掛ける ---
			Mat3 m = Mul(kLmsToLin, Mul(balance, kLinToLms));
			for (int i = 0; i < 3; ++i) {
				for (int j = 0; j < 3; ++j) { m[i][j] *= s.filter[i]; }
			}
			return m;
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== エンジンに1つの物 =====
	HdrPostProcess* HdrPostProcess::GetInstance() {
		static HdrPostProcess instance;
		return &instance;
	}

	// ===== 壊す（縮小した絵を GPU の後で捨てる） =====
	HdrPostProcess::~HdrPostProcess() {
		// エンジンの1つは Finalize で片付け済み（levelCount_ が 0）。別に作った物は GPU が使い終わってから捨てる
		if (levelCount_ > 0) { ReleaseLevels(); }
	}

	//=============================================================================
	// ブルームの縮小した絵
	//=============================================================================


	// ===== 縮小した絵を全部捨てる =====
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

	// ===== 画面の大きさに合わせて縮小した絵を作る =====
	void HdrPostProcess::EnsureLevels(int width, int height) {
		if (levelCount_ > 0 && builtWidth_ == width && builtHeight_ == height) { return; }
		ReleaseLevels();
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();
		// --- 描画先のビューの置き場 ---
		if (!rtvHeap_) {
			D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
			heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
			heapDesc.NumDescriptors = kMaxLevels;
			EW_CHECK_HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvHeap_)));
		}
		const UINT rtvSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

		// --- 段ごとにテクスチャ・描画先・読む窓を作る ---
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

	//=============================================================================
	// 描く
	//=============================================================================


	// ===== 全画面の三角形1枚で1段描く =====
	void HdrPostProcess::DrawPass(const char* pipeline, bool additive, Level& target, D3D12_GPU_DESCRIPTOR_HANDLE src,
		const void* params, size_t paramsSize) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		// --- 描画先にする ---
		BarrierBatch barriers;
		barriers.Transition(target.texture, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);

		commandList->OMSetRenderTargets(1, &target.rtv, false, nullptr);
		dx->SetRenderTargetFormat(DirectXCommon::kSceneColorFormat);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(target.width), static_cast<float>(target.height), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, target.width, target.height };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);

		// --- 描く ---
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

	// ===== ブルームのにじみの絵を作る =====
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
		// --- 小さいほうから拡大して足し戻す ---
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

	// ===== 今の描画先へトーンマップと画面の効果を掛ける =====
	void HdrPostProcess::DrawTonemap(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, D3D12_GPU_DESCRIPTOR_HANDLE bloom, float bloomIntensity, bool grayscale, float aspect) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		// --- パイプラインと読む絵 ---
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("Tonemap"));
		commandList->SetPipelineState(pipelines->GetPipelineState("Tonemap", BlendMode::kNone));
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->SetGraphicsRootDescriptorTable(0, src);
		commandList->SetGraphicsRootDescriptorTable(1, bloom);
		// --- シェーダに渡す値（範囲の外は丸める） ---
		TonemapParams p{};
		p.exposure = settings.exposure;
		p.bloomIntensity = bloomIntensity;
		p.tonemap = static_cast<int32_t>(settings.tonemap);
		p.flags = (settings.encodeSrgb ? kFlagSrgb : 0) | (grayscale ? kFlagGrayscale : 0);
		const Mat3 grading = GradingMatrix(settings);
		for (int i = 0; i < 3; ++i) {
			for (int j = 0; j < 3; ++j) { p.grading[i][j] = grading[i][j]; }
			p.grading[i][3] = 0.0f;
		}
		p.contrast = (std::max)(settings.contrast, 0.0f);
		p.saturation = (std::max)(settings.saturation, 0.0f);
		p.chromaticAberration = (std::max)(settings.chromaticAberration, 0.0f);
		p.radialBlur = std::clamp(settings.radialBlur, 0.0f, 1.0f);
		p.radialCenter[0] = settings.radialCenter[0];
		p.radialCenter[1] = settings.radialCenter[1];
		// 描画先の縦横比（ビネットを丸く・粒を正方形にする）
		p.aspect = aspect;
		p.grainIntensity = (std::max)(settings.grainIntensity, 0.0f);
		for (int i = 0; i < 3; ++i) {
			p.vignetteColor[i] = settings.vignetteColor[i];
			p.flashColor[i] = settings.flashColor[i];
		}
		p.vignetteIntensity = std::clamp(settings.vignetteIntensity, 0.0f, 1.0f);
		p.vignetteSmoothness = std::clamp(settings.vignetteSmoothness, 0.01f, 1.0f);
		p.grainSize = (std::max)(settings.grainSize, 1.0f);
		p.grainSeed = settings.grainSeed;
		p.flashIntensity = std::clamp(settings.flashIntensity, 0.0f, 1.0f);

		// --- そのフレームのリングに写して描く ---
		const auto upload = dx->AllocateUpload(sizeof(p));
		std::memcpy(upload.cpu, &p, sizeof(p));
		commandList->SetGraphicsRootConstantBufferView(2, upload.gpu);
		commandList->DrawInstanced(3, 1, 0, 0);
	}

	//=============================================================================
	// 仕上げる
	//=============================================================================


	// ===== ゲームの絵を画面の絵へ仕上げる =====
	void HdrPostProcess::Resolve(bool grayscale) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		const HdrSettings settings = settings_;
		settings_ = HdrSettings{}; // 次のフレームは、また受け取らなければ既定

		float bloomIntensity = 0.0f;
		const D3D12_GPU_DESCRIPTOR_HANDLE bloom = BuildBloom(settings, dx->GetSurfaceSRV(), dx->GetWidth(), dx->GetHeight(), bloomIntensity);

		// --- トーンマップ: 画面の絵へ（PreDrawToPostEffect で描画先・画面いっぱいのビューポートに戻る） ---
		dx->PreDrawToPostEffect();
		DrawTonemap(settings, dx->GetSurfaceSRV(), bloom, bloomIntensity, grayscale,
			static_cast<float>(dx->GetWidth()) / static_cast<float>((std::max)(dx->GetHeight(), 1)));
	}

	// ===== 好きな絵を好きな描画先へ仕上げる =====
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
		DrawTonemap(settings, src, bloom, bloomIntensity, false, static_cast<float>(dstWidth) / static_cast<float>((std::max)(dstHeight, 1)));
	}

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== 縮小した絵と置き場を手放す =====
	void HdrPostProcess::Finalize() {
		// 片付けは GPU の完了を待った後
		for (Level& level : levels_) { level.texture.Reset(); level.srvIndex = UINT32_MAX; }
		levelCount_ = 0;
		rtvHeap_.Reset();
	}
}
