#include "ComputePipeline.h"

#include <array>
#include <cassert>

#include "Base/GpuCheck.h"
#include "ShaderCompiler.h"
#include "Base/AssetPath.h"

namespace EwanEngine {

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	// ===== 1つだけの持ち主 =====
	ComputePipeline* ComputePipeline::GetInstance() {
		static ComputePipeline instance;
		return &instance;
	}

	// ===== パイプラインを全部作る =====
	void ComputePipeline::Initialize(ID3D12Device* device) {
		CreateSkinningComputePipeline(device);        // スキニング計算
		CreateGPUParticleInitComputePipeline(device);  // GPUパーティクル初期化
		CreateEmitParticleComputePipeline(device);    // GPUパーティクル放出
		CreateUpdateParticleComputePipeline(device);  // GPUパーティクル更新
	}

	// ===== パイプラインを全部手放す =====
	void ComputePipeline::Finalize() {
		for (int i = 0; i < static_cast<int>(ComputePipelineType::kCount); ++i) {
			rootSignatures_[i].Reset();
			pipelineStates_[i].Reset();
		}
	}

	//=============================================================================
	// パイプラインを作る
	//=============================================================================


	// ===== スキニングのパイプライン =====
	void ComputePipeline::CreateSkinningComputePipeline(ID3D12Device* device) {
		// --- シェーダ ---
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(EngineAssetW(L"shaders/Skinning.CS.hlsl"), L"cs_6_0");

		// --- ルートシグネチャの中身 ---
		// Compute Shader用デスクリプタレンジ定義 (t0, t1, t2, u0)
		std::array<D3D12_DESCRIPTOR_RANGE, 4> ranges = {};
		ranges[0] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // t0: MatrixPalette
		ranges[1] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // t1: InputVertices
		ranges[2] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // t2: Influences
		ranges[3] = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0: OutputVertices

		std::array<D3D12_ROOT_PARAMETER, 5> rootParameters = {};
		for (int i = 0; i < 4; ++i) {
			rootParameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
			rootParameters[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // Compute Shaderは常にALLを指定
			rootParameters[i].DescriptorTable.pDescriptorRanges = &ranges[i];
			rootParameters[i].DescriptorTable.NumDescriptorRanges = 1;
		}
		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: SkinningInformation
		rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[4].Descriptor.ShaderRegister = 0;

		// --- ルートシグネチャを作る ---
		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = static_cast<UINT>(rootParameters.size());
		rootSigDesc.pParameters = rootParameters.data();

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		EW_CHECK_HR(hr);

		const int index = static_cast<int>(ComputePipelineType::kSkinning);
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&rootSignatures_[index]));
		EW_CHECK_HR(hr);

		// --- パイプライン（PSO）を作る ---
		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = rootSignatures_[index].Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&pipelineStates_[index]));
		EW_CHECK_HR(hr);
	}

	// ===== GPU の粒の初期化のパイプライン =====
	void ComputePipeline::CreateGPUParticleInitComputePipeline(ID3D12Device* device) {
		// --- シェーダ ---
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(EngineAssetW(L"shaders/InitializeParticle2D.CS.hlsl"), L"cs_6_0");

		// --- ルートシグネチャの中身 ---
		D3D12_DESCRIPTOR_RANGE particleRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0: Particles
		D3D12_DESCRIPTOR_RANGE freeListIndexRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u1: FreeListIndex
		D3D12_DESCRIPTOR_RANGE freeListRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u2: FreeList

		std::array<D3D12_ROOT_PARAMETER, 4> rootParameters = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].DescriptorTable.pDescriptorRanges = &particleRange;
		rootParameters[0].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[1].DescriptorTable.pDescriptorRanges = &freeListIndexRange;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = &freeListRange;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = 1;

		// 32ビット定数：最大パーティクル数 (b2)
		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[3].Constants.ShaderRegister = 2;
		rootParameters[3].Constants.RegisterSpace = 0;
		rootParameters[3].Constants.Num32BitValues = 1;

		// --- ルートシグネチャを作る ---
		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = static_cast<UINT>(rootParameters.size());
		rootSigDesc.pParameters = rootParameters.data();

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		EW_CHECK_HR(hr);

		const int index = static_cast<int>(ComputePipelineType::kGPUParticleInit);
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&rootSignatures_[index]));
		EW_CHECK_HR(hr);

		// --- パイプライン（PSO）を作る ---
		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = rootSignatures_[index].Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&pipelineStates_[index]));
		EW_CHECK_HR(hr);
	}

	// ===== GPU の粒を出すパイプライン =====
	void ComputePipeline::CreateEmitParticleComputePipeline(ID3D12Device* device) {
		// --- シェーダ ---
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(EngineAssetW(L"shaders/EmitParticle.CS.hlsl"), L"cs_6_0");

		// --- ルートシグネチャの中身 ---
		D3D12_DESCRIPTOR_RANGE particleRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0
		D3D12_DESCRIPTOR_RANGE freeListIndexRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u1
		D3D12_DESCRIPTOR_RANGE freeListRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u2

		std::array<D3D12_ROOT_PARAMETER, 6> rootParameters = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: EmitterSphere
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b1: PerFrame情報 (Time Delta等)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[1].Descriptor.ShaderRegister = 1;

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = &particleRange;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[3].DescriptorTable.pDescriptorRanges = &freeListIndexRange;
		rootParameters[3].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[4].DescriptorTable.pDescriptorRanges = &freeListRange;
		rootParameters[4].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;   // b2: 最大数定数
		rootParameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[5].Constants.ShaderRegister = 2;
		rootParameters[5].Constants.RegisterSpace = 0;
		rootParameters[5].Constants.Num32BitValues = 1;

		// --- ルートシグネチャを作る ---
		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = static_cast<UINT>(rootParameters.size());
		rootSigDesc.pParameters = rootParameters.data();

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		EW_CHECK_HR(hr);

		const int index = static_cast<int>(ComputePipelineType::kEmitParticle);
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&rootSignatures_[index]));
		EW_CHECK_HR(hr);

		// --- パイプライン（PSO）を作る ---
		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = rootSignatures_[index].Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&pipelineStates_[index]));
		EW_CHECK_HR(hr);
	}

	// ===== GPU の粒を動かすパイプライン =====
	void ComputePipeline::CreateUpdateParticleComputePipeline(ID3D12Device* device) {
		// --- シェーダ ---
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(EngineAssetW(L"shaders/UpdateParticle.CS.hlsl"), L"cs_6_0");

		// --- ルートシグネチャの中身 ---
		D3D12_DESCRIPTOR_RANGE particleRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0
		D3D12_DESCRIPTOR_RANGE freeListIndexRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u1
		D3D12_DESCRIPTOR_RANGE freeListRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u2

		std::array<D3D12_ROOT_PARAMETER, 6> rootParameters = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b1: PerFrame情報 (Update専用構成)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].Descriptor.ShaderRegister = 1;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[1].DescriptorTable.pDescriptorRanges = &particleRange;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = &freeListIndexRange;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[3].DescriptorTable.pDescriptorRanges = &freeListRange;
		rootParameters[3].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;   // b2: 最大数定数
		rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[4].Constants.ShaderRegister = 2;
		rootParameters[4].Constants.RegisterSpace = 0;
		rootParameters[4].Constants.Num32BitValues = 1;

		rootParameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b3: 寿命に沿った変化
		rootParameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[5].Descriptor.ShaderRegister = 3;

		// --- ルートシグネチャを作る ---
		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = static_cast<UINT>(rootParameters.size());
		rootSigDesc.pParameters = rootParameters.data();

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		EW_CHECK_HR(hr);

		const int index = static_cast<int>(ComputePipelineType::kUpdateParticle);
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&rootSignatures_[index]));
		EW_CHECK_HR(hr);

		// --- パイプライン（PSO）を作る ---
		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = rootSignatures_[index].Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&pipelineStates_[index]));
		EW_CHECK_HR(hr);
	}
}
