#include "SkyEnvironment.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"
#include "Graphics/GraphicsPipeline.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		constexpr int kFaces = 6;
		constexpr int kSampleCount = 64;

		/// <summary>EnvPrefilter.PS.hlsl の PrefilterParams と同じ並び</summary>
		struct PrefilterParams {
			int32_t face;
			float roughness;
			int32_t sampleCount;
			float pad;
		};

		// ===== 立方体の面ごとの向きの行列 =====
		/// <summary>
		/// 面ごとの「画面の点 → 向き」の行列。空のシェーダは (ndc.x, ndc.y, 1, 1) × この行列 − カメラの位置 を向きにするので、
		/// 行に 右・上・前・カメラの位置 を並べる。向きは D3D の立方体の絵の決まり（EnvPrefilter.PS.hlsl の CubeDirection と同じ）
		/// </summary>
		MyMath::Matrix4x4 FaceMatrix(int face, const MyMath::Vector3& camera) {
			// 1つの面の 右・上・前（入れ子の std::array は、要素の型を書くと中括弧を重ねずに済む）
			using Row = std::array<float, 3>;
			using Basis = std::array<Row, 3>;
			static constexpr std::array<Basis, kFaces> kAxes = {
				Basis{ Row{ 0, 0, -1 }, Row{ 0, 1, 0 }, Row{ 1, 0, 0 } },   // +X
				Basis{ Row{ 0, 0, 1 }, Row{ 0, 1, 0 }, Row{ -1, 0, 0 } },   // -X
				Basis{ Row{ 1, 0, 0 }, Row{ 0, 0, -1 }, Row{ 0, 1, 0 } },   // +Y
				Basis{ Row{ 1, 0, 0 }, Row{ 0, 0, 1 }, Row{ 0, -1, 0 } },   // -Y
				Basis{ Row{ 1, 0, 0 }, Row{ 0, 1, 0 }, Row{ 0, 0, 1 } },    // +Z
				Basis{ Row{ -1, 0, 0 }, Row{ 0, 1, 0 }, Row{ 0, 0, -1 } },  // -Z
			};
			MyMath::Matrix4x4 m{};
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) { m.m[r][c] = kAxes[face][r][c]; }
			}
			m.m[3][0] = camera.x;
			m.m[3][1] = camera.y;
			m.m[3][2] = camera.z;
			m.m[3][3] = 1.0f;
			return m;
		}

		// ===== 焼き直すかを比べる値 =====
		/// <summary>焼き直すかを決めるための写し（毎フレーム変わってよい物は消す）</summary>
		SkyShaderParams Key(const SkyShaderParams& sky) {
			SkyShaderParams key = sky;
			key.inverseViewProjection = {};
			key.cameraPosition = {};
			key.cloudOffset = {};
			return key;
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 壊す（絵と SRV を GPU の後で返す） =====
	SkyEnvironment::~SkyEnvironment() {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		dx->ReleaseAfterGpu(std::move(source_.resource));
		dx->ReleaseAfterGpu(std::move(prefiltered_.resource));
		if (sourceSrv_ != UINT32_MAX) { dx->FreeSrvIndex(sourceSrv_); }
		if (prefilteredSrv_ != UINT32_MAX) { dx->FreeSrvIndex(prefilteredSrv_); }
	}

	// ===== 立方体の絵を2枚作る =====
	void SkyEnvironment::Create() {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();
		// --- 描画先のビューの置き場（元の絵の6面＋ぼかした絵の段 × 6面） ---
		D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		heapDesc.NumDescriptors = kFaces + kFaces * kMipCount;
		EW_CHECK_HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvHeap_)));
		const UINT rtvSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

		// --- 立方体の絵とビューを作る ---
		auto createCube = [&](GpuResource& target, int mips, uint32_t& srvIndex, int rtvStart) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Width = kSize;
			desc.Height = kSize;
			desc.DepthOrArraySize = kFaces;
			desc.MipLevels = static_cast<UINT16>(mips);
			desc.Format = DirectXCommon::kSceneColorFormat;
			desc.SampleDesc.Count = 1;
			desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
			D3D12_HEAP_PROPERTIES heap{};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			EW_CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&resource)));
			target.Attach(std::move(resource), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

			// 描く先は「段 × 面」ごとに1つ
			for (int mip = 0; mip < mips; ++mip) {
				for (int face = 0; face < kFaces; ++face) {
					D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
					rtvDesc.Format = DirectXCommon::kSceneColorFormat;
					rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
					rtvDesc.Texture2DArray.MipSlice = mip;
					rtvDesc.Texture2DArray.FirstArraySlice = face;
					rtvDesc.Texture2DArray.ArraySize = 1;
					D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
					handle.ptr += static_cast<SIZE_T>(rtvSize) * (rtvStart + mip * kFaces + face);
					device->CreateRenderTargetView(target.Get(), &rtvDesc, handle);
				}
			}
			// 読むときは立方体として
			srvIndex = dx->AllocateSrvIndex();
			D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
			srvDesc.Format = DirectXCommon::kSceneColorFormat;
			srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
			srvDesc.TextureCube.MipLevels = mips;
			device->CreateShaderResourceView(target.Get(), &srvDesc, dx->GetSrvCPUHandle(srvIndex));
		};
		createCube(source_, 1, sourceSrv_, 0);
		createCube(prefiltered_, kMipCount, prefilteredSrv_, kFaces);
	}

	// ===== ぼかした立方体の絵の SRV =====
	D3D12_GPU_DESCRIPTOR_HANDLE SkyEnvironment::GetSrv() const {
		if (!baked_) { return {}; }
		return DirectXCommon::GetInstance()->GetSrvGPUHandle(prefilteredSrv_);
	}

	//=============================================================================
	// 焼く
	//=============================================================================


	// ===== 1つの面に全画面の三角形を描く =====
	void SkyEnvironment::DrawFace(D3D12_CPU_DESCRIPTOR_HANDLE rtv, int size) {
		ID3D12GraphicsCommandList* commandList = DirectXCommon::GetInstance()->GetCommandList();
		commandList->OMSetRenderTargets(1, &rtv, false, nullptr);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, size, size };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);
		commandList->DrawInstanced(3, 1, 0, 0);
	}

	// ===== 空の値が変わっていれば焼き直す =====
	bool SkyEnvironment::Update(const SkyShaderParams& sky) {
		// --- 焼き直すかを決める ---
		const SkyShaderParams key = Key(sky);
		if (baked_ && std::memcmp(&key, &last_, sizeof(key)) == 0) { return false; }
		last_ = key;
		if (!source_) { Create(); }

		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		ID3D12Device* device = dx->GetDevice().Get();
		const UINT rtvSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		auto rtvAt = [&](int index) {
			D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
			handle.ptr += static_cast<SIZE_T>(rtvSize) * index;
			return handle;
		};
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		dx->SetRenderTargetFormat(DirectXCommon::kSceneColorFormat);
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		// --- 1. 6つの面に空を描く（太陽の円盤なし） ---
		BarrierBatch barriers;
		barriers.Transition(source_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);
		commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("Sky"));
		commandList->SetPipelineState(pipelines->GetPipelineState("Sky", BlendMode::kNone));
		for (int face = 0; face < kFaces; ++face) {
			SkyShaderParams params = sky;
			params.mode |= SkyShaderParams::kModeNoSunDisk;
			params.inverseViewProjection = FaceMatrix(face, sky.cameraPosition);
			const auto upload = dx->AllocateUpload(sizeof(params));
			std::memcpy(upload.cpu, &params, sizeof(params));
			commandList->SetGraphicsRootConstantBufferView(0, upload.gpu);
			DrawFace(rtvAt(face), kSize);
		}

		// --- 2. 段ごとにざらつきを上げてぼかす ---
		barriers.Transition(source_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		barriers.Transition(prefiltered_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		barriers.Flush(commandList);
		commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("EnvPrefilter"));
		commandList->SetPipelineState(pipelines->GetPipelineState("EnvPrefilter", BlendMode::kNone));
		commandList->SetGraphicsRootDescriptorTable(0, dx->GetSrvGPUHandle(sourceSrv_));
		for (int mip = 0; mip < kMipCount; ++mip) {
			const int size = (std::max)(kSize >> mip, 1);
			for (int face = 0; face < kFaces; ++face) {
				PrefilterParams params{};
				params.face = face;
				params.roughness = static_cast<float>(mip) / static_cast<float>(kMipCount - 1);
				params.sampleCount = kSampleCount;
				const auto upload = dx->AllocateUpload(sizeof(params));
				std::memcpy(upload.cpu, &params, sizeof(params));
				commandList->SetGraphicsRootConstantBufferView(1, upload.gpu);
				DrawFace(rtvAt(kFaces + mip * kFaces + face), size);
			}
		}
		barriers.Transition(prefiltered_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		barriers.Flush(commandList);
		baked_ = true;
		return true;
	}
}
