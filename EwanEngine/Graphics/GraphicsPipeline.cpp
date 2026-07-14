#include "GraphicsPipeline.h"
#include "ShaderCompiler.h"
#include <cassert>

namespace EwanEngine {

	// 各ブレンドモードにおけるレンダーターゲットのブレンド設定を適用するヘルパー関数
	void SetBlendState(D3D12_RENDER_TARGET_BLEND_DESC& blendDesc, BlendMode blendMode) {
		// すべてのカラーチャンネル（RGBA）への書き込みを許可
		blendDesc.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

		switch (blendMode) {
		case BlendMode::kNone: // ブレンドなし（不透明）
			blendDesc.BlendEnable = FALSE;
			break;

		case BlendMode::kNormal: // 通常ブレンド（半透明）
			blendDesc.BlendEnable = TRUE;
			blendDesc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
			blendDesc.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
			blendDesc.BlendOp = D3D12_BLEND_OP_ADD;
			blendDesc.SrcBlendAlpha = D3D12_BLEND_ONE;
			blendDesc.DestBlendAlpha = D3D12_BLEND_ZERO;
			blendDesc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
			break;

		case BlendMode::kAdd: // 加算ブレンド
			blendDesc.BlendEnable = TRUE;
			blendDesc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
			blendDesc.DestBlend = D3D12_BLEND_ONE;
			blendDesc.BlendOp = D3D12_BLEND_OP_ADD;
			blendDesc.SrcBlendAlpha = D3D12_BLEND_ONE;
			blendDesc.DestBlendAlpha = D3D12_BLEND_ZERO;
			blendDesc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
			break;

		case BlendMode::kSubtract: // 減算ブレンド
			blendDesc.BlendEnable = TRUE;
			blendDesc.SrcBlend = D3D12_BLEND_SRC_ALPHA;
			blendDesc.DestBlend = D3D12_BLEND_ONE;
			blendDesc.BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
			blendDesc.SrcBlendAlpha = D3D12_BLEND_ONE;
			blendDesc.DestBlendAlpha = D3D12_BLEND_ZERO;
			blendDesc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
			break;

		case BlendMode::kMultiply: // 乗算ブレンド
			blendDesc.BlendEnable = TRUE;
			blendDesc.SrcBlend = D3D12_BLEND_ZERO;
			blendDesc.DestBlend = D3D12_BLEND_SRC_COLOR;
			blendDesc.BlendOp = D3D12_BLEND_OP_ADD;
			blendDesc.SrcBlendAlpha = D3D12_BLEND_ONE;
			blendDesc.DestBlendAlpha = D3D12_BLEND_ZERO;
			blendDesc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
			break;

		case BlendMode::kScreen: // スクリーンブレンド
			blendDesc.BlendEnable = TRUE;
			blendDesc.SrcBlend = D3D12_BLEND_INV_DEST_COLOR;
			blendDesc.DestBlend = D3D12_BLEND_ONE;
			blendDesc.BlendOp = D3D12_BLEND_OP_ADD;
			blendDesc.SrcBlendAlpha = D3D12_BLEND_ONE;
			blendDesc.DestBlendAlpha = D3D12_BLEND_ZERO;
			blendDesc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
			break;
		}
	}

	GraphicsPipeline* GraphicsPipeline::GetInstance() {
		static GraphicsPipeline instance;
		return &instance;
	}

	void GraphicsPipeline::Initialize(ID3D12Device* device) {
		// --- グラフィックスパイプライン（描画用）の生成 ---
		CreateObject3dPipeline(device);       // 3Dモデル用 [0]
		CreateCloth3dPipeline(device);        // 3D布シミュレーション用 [1]
		CreateSpritePipeline(device);         // 2D標準スプライト用 [2]
		CreateWaveSpritePipeline(device);     // 水面・波スプライト用 [3]
		CreateParticle2DPipeline(device);     // 2Dパーティクル用 [4]
		CreateSkinningPipeline(device);       // 3D骨組みスキニング用 [5]
		CreateSkyboxPipeline(device);         // 背景スカイボックス用 [6]
		CreateGPUParticlePipeline(device);    // GPUパーティクル描画用 [7]

		// --- コンピュートパイプライン（計算用）の生成 ---
		CreateSkinningComputePipeline(device);        // スキニング計算
		CreateGPUParticleInitComputePipeline(device);  // GPUパーティクル初期化
		CreateEmitParticleComputePipeline(device);    // GPUパーティクル放出
		CreateUpdateParticleComputePipeline(device);  // GPUパーティクル更新
	}

	void GraphicsPipeline::Finalize() {
		// グラフィックス用リソースの解放
		for (int i = 0; i < static_cast<int>(PipelineType::kCount); ++i) {
			rootSignatures_[i].Reset();
			for (int j = 0; j < static_cast<int>(BlendMode::kCount); ++j) {
				pipelineStates_[i][j].Reset();
			}
		}

		// コンピュート用リソースの解放
		skinningComputeRootSignature_.Reset();
		skinningComputePipelineState_.Reset();

		gpuParticleInitComputeRootSignature_.Reset();
		gpuParticleInitComputePipelineState_.Reset();

		emitParticleComputeRootSignature_.Reset();
		emitParticleComputePipelineState_.Reset();

		updateParticleComputeRootSignature_.Reset();
		updateParticleComputePipelineState_.Reset();
	}

	void GraphicsPipeline::CreateObject3dPipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		// 1. シェーダーのコンパイル
		auto vsBlob = shaderCompiler->Compile(L"shaders/Object3D.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Object3D.PS.hlsl", L"ps_6_0");

		// 2. RootSignatureの定義
		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		// DescriptorRange: ピクセルシェーダー用メインテクスチャ (t0)
		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = 0;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// DescriptorRange: 環境マップ用テクスチャ (t1)
		D3D12_DESCRIPTOR_RANGE descriptorRangeEnv[1] = {};
		descriptorRangeEnv[0].BaseShaderRegister = 1;
		descriptorRangeEnv[0].NumDescriptors = 1;
		descriptorRangeEnv[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeEnv[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// ルートパラメーターの設定 (全9個)
		D3D12_ROOT_PARAMETER rootParameters[9] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Material (Pixel)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b1: WorldTransform (Vertex)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[1].Descriptor.ShaderRegister = 1;

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: Main Texture (Pixel)
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRange;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange);

		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b2: DirectionalLight (Pixel)
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[3].Descriptor.ShaderRegister = 2;

		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b2: Camera (Vertex)
		rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[4].Descriptor.ShaderRegister = 2;

		rootParameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b3: PointLight (Pixel)
		rootParameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[5].Descriptor.ShaderRegister = 3;

		rootParameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b4: Fog / Control (Pixel)
		rootParameters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[6].Descriptor.ShaderRegister = 4;

		rootParameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b5: SpotLight (Pixel)
		rootParameters[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[7].Descriptor.ShaderRegister = 5;

		rootParameters[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t1: Environment Map (Pixel)
		rootParameters[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[8].DescriptorTable.pDescriptorRanges = descriptorRangeEnv;
		rootParameters[8].DescriptorTable.NumDescriptorRanges = 1;

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		// 静的サンプラーの設定（テクスチャの補間方法）
		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		// シリアライズと生成
		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob = nullptr;
		Microsoft::WRL::ComPtr<ID3DBlob> errorBlob = nullptr;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));

		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kObject3d)]));
		assert(SUCCEEDED(hr));

		// 3. PipelineStateObject (PSO) の作成
		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kObject3d)].Get();

		// 頂点レイアウト情報
		D3D12_INPUT_ELEMENT_DESC inputElementDescs[3] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[2] = { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D12_APPEND_ALIGNED_ELEMENT };
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		// ラスタライザの設定：3Dなので背面カリングを有効化
		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;

		// 深度（Zバッファ）テストの設定
		psoDesc.DepthStencilState.DepthEnable = TRUE;
		psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		// 全ブレンドモード分のPSOを生成して配列に格納
		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kObject3d)][i].Attach(pipelineState);
		}
	}

	void GraphicsPipeline::CreateCloth3dPipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		auto vsBlob = shaderCompiler->Compile(L"shaders/Object3D.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Object3D.PS.hlsl", L"ps_6_0");

		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = 0;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE descriptorRangeEnv[1] = {};
		descriptorRangeEnv[0].BaseShaderRegister = 1;
		descriptorRangeEnv[0].NumDescriptors = 1;
		descriptorRangeEnv[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeEnv[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[9] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; rootParameters[1].Descriptor.ShaderRegister = 1;
		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRange; rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange);
		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[3].Descriptor.ShaderRegister = 2;
		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; rootParameters[4].Descriptor.ShaderRegister = 2;
		rootParameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[5].Descriptor.ShaderRegister = 3;
		rootParameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[6].Descriptor.ShaderRegister = 4;
		rootParameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[7].Descriptor.ShaderRegister = 5;
		rootParameters[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rootParameters[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; rootParameters[8].DescriptorTable.pDescriptorRanges = descriptorRangeEnv; rootParameters[8].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeEnv);

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = staticSamplers[0].AddressV = staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kCloth3d)]));
		assert(SUCCEEDED(hr));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kCloth3d)].Get();

		D3D12_INPUT_ELEMENT_DESC inputElementDescs[3] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[2] = { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D12_APPEND_ALIGNED_ELEMENT };
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		// ★Cloth用設定：ひらひら揺れる布は裏面も描画したいため、カリングを無効化（CULL_MODE_NONE）
		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;

		psoDesc.DepthStencilState.DepthEnable = TRUE;
		psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kCloth3d)][i].Attach(pipelineState);
		}
	}

	void GraphicsPipeline::CreateSpritePipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		// スプライト専用シェーダーをコンパイル
		auto vsBlob = shaderCompiler->Compile(L"shaders/Sprite.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Sprite.PS.hlsl", L"ps_6_0");

		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = 0;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// Spriteに必要な最小限のパラメーター構成（Material, Transform, Texture）
		D3D12_ROOT_PARAMETER rootParameters[3] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Material (Pixel)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Transform (Vertex)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[1].Descriptor.ShaderRegister = 0;

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: Texture (Pixel)
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRange;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange);

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = staticSamplers[0].AddressV = staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kSprite)]));
		assert(SUCCEEDED(hr));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kSprite)].Get();

		// スプライトは法線（NORMAL）が不要なため削減したレイアウト構造
		D3D12_INPUT_ELEMENT_DESC inputElementDescs[2] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; // 2Dなのでカリングなし
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		psoDesc.DepthStencilState.DepthEnable = FALSE;           // 2Dなので深度テストはOFF
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		// 通常スプライトでも加算・減算などのブレンドモードが動くようにループ処理
		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kSprite)][i].Attach(pipelineState);
		}
	}

	void GraphicsPipeline::CreateWaveSpritePipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		// 頂点シェーダーは共通、ピクセルシェーダーは波専用(WaveSprite.PS.hlsl)を適用
		auto vsBlob = shaderCompiler->Compile(L"shaders/Sprite.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/WaveSprite.PS.hlsl", L"ps_6_0");

		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		// t0: 背景Surface（バックバッファ等のテクスチャ）
		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = 0;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// t1: 自身のテクスチャ（ノイズマップやuvChecker用など）
		D3D12_DESCRIPTOR_RANGE descriptorRangeT1[1] = {};
		descriptorRangeT1[0].BaseShaderRegister = 1;
		descriptorRangeT1[0].NumDescriptors = 1;
		descriptorRangeT1[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeT1[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[4] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Material (Pixel)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Transform (Vertex)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[1].Descriptor.ShaderRegister = 0;

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: 背景テクスチャ
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRange;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange);

		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t1: 自身用個別テクスチャ
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[3].DescriptorTable.pDescriptorRanges = descriptorRangeT1;
		rootParameters[3].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeT1);

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = staticSamplers[0].AddressV = staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kWaveSprite)]));
		assert(SUCCEEDED(hr));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kWaveSprite)].Get();

		D3D12_INPUT_ELEMENT_DESC inputElementDescs[2] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		psoDesc.DepthStencilState.DepthEnable = FALSE;
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		// 全てのブレンドループを回して kWaveSprite へ登録
		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kWaveSprite)][i].Attach(pipelineState);
		}
	}

	void GraphicsPipeline::CreateParticle2DPipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		auto vsBlob = shaderCompiler->Compile(L"shaders/Particle2D.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Particle2D.PS.hlsl", L"ps_6_0");

		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		// t0 (Vertex): StructuredBuffer<TransformationMatrix> 
		D3D12_DESCRIPTOR_RANGE descriptorRangeVS[1] = {};
		descriptorRangeVS[0].BaseShaderRegister = 0;
		descriptorRangeVS[0].NumDescriptors = 1;
		descriptorRangeVS[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeVS[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// t0 (Pixel): Texture2D
		D3D12_DESCRIPTOR_RANGE descriptorRangePS[1] = {};
		descriptorRangePS[0].BaseShaderRegister = 0;
		descriptorRangePS[0].NumDescriptors = 1;
		descriptorRangePS[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangePS[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[3] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Material (Pixel)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: インスタンス配列バッファ (Vertex)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[1].DescriptorTable.pDescriptorRanges = descriptorRangeVS;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeVS);

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: テクスチャ (Pixel)
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRangePS;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangePS);

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = staticSamplers[0].AddressV = staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kParticle2D)]));
		assert(SUCCEEDED(hr));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kParticle2D)].Get();

		D3D12_INPUT_ELEMENT_DESC inputElementDescs[2] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		psoDesc.DepthStencilState.DepthEnable = FALSE;
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kParticle2D)][i].Attach(pipelineState);
		}
	}

	void GraphicsPipeline::CreateSkinningPipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		// スキニング用頂点シェーダー + 既存Object3Dのピクセルシェーダー
		auto vsBlob = shaderCompiler->Compile(L"shaders/SkinningObject3d.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Object3D.PS.hlsl", L"ps_6_0");

		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		D3D12_DESCRIPTOR_RANGE descriptorRangeTexture[1] = {};
		descriptorRangeTexture[0].BaseShaderRegister = 0;
		descriptorRangeTexture[0].NumDescriptors = 1;
		descriptorRangeTexture[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeTexture[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// t0 (Vertex): StructuredBuffer<Well> gMatrixPalette 用
		D3D12_DESCRIPTOR_RANGE descriptorRangePalette[1] = {};
		descriptorRangePalette[0].BaseShaderRegister = 0;
		descriptorRangePalette[0].NumDescriptors = 1;
		descriptorRangePalette[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangePalette[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE descriptorRangeEnv[1] = {};
		descriptorRangeEnv[0].BaseShaderRegister = 1;
		descriptorRangeEnv[0].NumDescriptors = 1;
		descriptorRangeEnv[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeEnv[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// ルートパラメーター設定（Object3Dの設定にマトリクスパレットSRVを追加した構成）
		D3D12_ROOT_PARAMETER rootParameters[10] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; rootParameters[1].Descriptor.ShaderRegister = 1;
		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRangeTexture; rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeTexture);
		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[3].Descriptor.ShaderRegister = 2;
		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; rootParameters[4].Descriptor.ShaderRegister = 2;
		rootParameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[5].Descriptor.ShaderRegister = 3;
		rootParameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[6].Descriptor.ShaderRegister = 4;
		rootParameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rootParameters[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[7].Descriptor.ShaderRegister = 5;
		rootParameters[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rootParameters[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; rootParameters[8].DescriptorTable.pDescriptorRanges = descriptorRangePalette; rootParameters[8].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangePalette); // ボーン行列パレット
		rootParameters[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rootParameters[9].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;  rootParameters[9].DescriptorTable.pDescriptorRanges = descriptorRangeEnv; rootParameters[9].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeEnv);

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = staticSamplers[0].AddressV = staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kSkinning)]));
		assert(SUCCEEDED(hr));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kSkinning)].Get();

		// スキニングモデル用の頂点レイアウト情報。影響度(WEIGHT)とボーン番号(INDEX)を別スロット(slot=1)で受け取る
		D3D12_INPUT_ELEMENT_DESC inputElementDescs[5] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[2] = { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[3] = { "WEIGHT",   0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, D3D12_APPEND_ALIGNED_ELEMENT }; // slot=1
		inputElementDescs[4] = { "INDEX",    0, DXGI_FORMAT_R32G32B32A32_SINT,  1, D3D12_APPEND_ALIGNED_ELEMENT }; // slot=1
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		psoDesc.DepthStencilState.DepthEnable = TRUE;
		psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kSkinning)][i].Attach(pipelineState);
		}
	}

	void GraphicsPipeline::CreateSkyboxPipeline(ID3D12Device* device) {
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto vsBlob = shaderCompiler->Compile(L"shaders/Skybox.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Skybox.PS.hlsl", L"ps_6_0");

		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = 0;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[2] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: WVP行列 (Vertex)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: Cubemapテクスチャ (Pixel)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[1].DescriptorTable.pDescriptorRanges = descriptorRange;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;

		// スカイボックス用サンプラー：境界線の継ぎ目を防ぐためにクランプ(CLAMP)に設定
		D3D12_STATIC_SAMPLER_DESC sampler{};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		sampler.ShaderRegister = 0;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;

		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = _countof(rootParameters);
		rootSigDesc.pParameters = rootParameters;
		rootSigDesc.NumStaticSamplers = 1;
		rootSigDesc.pStaticSamplers = &sampler;
		rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kSkybox)]));
		assert(SUCCEEDED(hr));

		D3D12_INPUT_ELEMENT_DESC inputElement[1] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kSkybox)].Get();
		psoDesc.InputLayout = { inputElement, _countof(inputElement) };
		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK; // 内向きに作成されたジオメトリなら通常のBACKでOK
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;

		// スカイボックスは最奥に描画するため深度値の上書きを行わない（DEPTH_WRITE_MASK_ZERO）
		psoDesc.DepthStencilState.DepthEnable = TRUE;
		psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
		psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

		ID3D12PipelineState* pipelineState = nullptr;
		hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
		assert(SUCCEEDED(hr));
		pipelineStates_[static_cast<int>(PipelineType::kSkybox)][static_cast<int>(BlendMode::kNormal)].Attach(pipelineState);
	}

	void GraphicsPipeline::CreateSkinningComputePipeline(ID3D12Device* device) {
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(L"shaders/Skinning.CS.hlsl", L"cs_6_0");

		// Compute Shader用デスクリプタレンジ定義 (t0, t1, t2, u0)
		D3D12_DESCRIPTOR_RANGE ranges[4] = {};
		ranges[0] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // t0: MatrixPalette
		ranges[1] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // t1: InputVertices
		ranges[2] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // t2: Influences
		ranges[3] = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0: OutputVertices

		D3D12_ROOT_PARAMETER rootParameters[5] = {};
		for (int i = 0; i < 4; ++i) {
			rootParameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
			rootParameters[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // Compute Shaderは常にALLを指定
			rootParameters[i].DescriptorTable.pDescriptorRanges = &ranges[i];
			rootParameters[i].DescriptorTable.NumDescriptorRanges = 1;
		}
		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: SkinningInformation
		rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[4].Descriptor.ShaderRegister = 0;

		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = _countof(rootParameters);
		rootSigDesc.pParameters = rootParameters;

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&skinningComputeRootSignature_));
		assert(SUCCEEDED(hr));

		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = skinningComputeRootSignature_.Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&skinningComputePipelineState_));
		assert(SUCCEEDED(hr));
	}

	void GraphicsPipeline::CreateGPUParticleInitComputePipeline(ID3D12Device* device) {
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(L"shaders/InitializeParticle2D.CS.hlsl", L"cs_6_0");

		D3D12_DESCRIPTOR_RANGE particleRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0: Particles
		D3D12_DESCRIPTOR_RANGE freeListIndexRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u1: FreeListIndex
		D3D12_DESCRIPTOR_RANGE freeListRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u2: FreeList

		D3D12_ROOT_PARAMETER rootParameters[4] = {};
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

		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = _countof(rootParameters);
		rootSigDesc.pParameters = rootParameters;

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&gpuParticleInitComputeRootSignature_));
		assert(SUCCEEDED(hr));

		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = gpuParticleInitComputeRootSignature_.Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&gpuParticleInitComputePipelineState_));
		assert(SUCCEEDED(hr));
	}

	void GraphicsPipeline::CreateEmitParticleComputePipeline(ID3D12Device* device) {
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(L"shaders/EmitParticle.CS.hlsl", L"cs_6_0");

		D3D12_DESCRIPTOR_RANGE particleRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0
		D3D12_DESCRIPTOR_RANGE freeListIndexRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u1
		D3D12_DESCRIPTOR_RANGE freeListRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u2

		D3D12_ROOT_PARAMETER rootParameters[6] = {};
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

		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = _countof(rootParameters);
		rootSigDesc.pParameters = rootParameters;

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&emitParticleComputeRootSignature_));
		assert(SUCCEEDED(hr));

		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = emitParticleComputeRootSignature_.Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&emitParticleComputePipelineState_));
		assert(SUCCEEDED(hr));
	}

	void GraphicsPipeline::CreateUpdateParticleComputePipeline(ID3D12Device* device) {
		auto shaderCompiler = ShaderCompiler::GetInstance();
		auto computeShaderBlob = shaderCompiler->Compile(L"shaders/UpdateParticle.CS.hlsl", L"cs_6_0");

		D3D12_DESCRIPTOR_RANGE particleRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u0
		D3D12_DESCRIPTOR_RANGE freeListIndexRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u1
		D3D12_DESCRIPTOR_RANGE freeListRange = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; // u2

		D3D12_ROOT_PARAMETER rootParameters[5] = {};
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

		D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
		rootSigDesc.NumParameters = _countof(rootParameters);
		rootSigDesc.pParameters = rootParameters;

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
			IID_PPV_ARGS(&updateParticleComputeRootSignature_));
		assert(SUCCEEDED(hr));

		D3D12_COMPUTE_PIPELINE_STATE_DESC computePipelineStateDesc{};
		computePipelineStateDesc.CS = { computeShaderBlob->GetBufferPointer(), computeShaderBlob->GetBufferSize() };
		computePipelineStateDesc.pRootSignature = updateParticleComputeRootSignature_.Get();

		hr = device->CreateComputePipelineState(&computePipelineStateDesc, IID_PPV_ARGS(&updateParticleComputePipelineState_));
		assert(SUCCEEDED(hr));
	}

	void GraphicsPipeline::CreateGPUParticlePipeline(ID3D12Device* device) {
		HRESULT hr = S_FALSE;
		auto shaderCompiler = ShaderCompiler::GetInstance();

		// VSはGPUパーティクル専用、PSは2Dパーティクル共通のシンプルな構成を流用
		auto vsBlob = shaderCompiler->Compile(L"shaders/GPUParticle.VS.hlsl", L"vs_6_0");
		auto psBlob = shaderCompiler->Compile(L"shaders/Particle2D.PS.hlsl", L"ps_6_0");

		D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
		descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		// t0 (Vertex): StructuredBuffer<Particle>
		D3D12_DESCRIPTOR_RANGE descriptorRangeVS[1] = {};
		descriptorRangeVS[0].BaseShaderRegister = 0;
		descriptorRangeVS[0].NumDescriptors = 1;
		descriptorRangeVS[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangeVS[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// t0 (Pixel): Texture2D
		D3D12_DESCRIPTOR_RANGE descriptorRangePS[1] = {};
		descriptorRangePS[0].BaseShaderRegister = 0;
		descriptorRangePS[0].NumDescriptors = 1;
		descriptorRangePS[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRangePS[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[4] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: Material (Pixel)
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[0].Descriptor.ShaderRegister = 0;

		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: CSが更新したパーティクル構造体配列 (Vertex)
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[1].DescriptorTable.pDescriptorRanges = descriptorRangeVS;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeVS);

		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0: 描画テクスチャ (Pixel)
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRangePS;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangePS);

		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;              // b0: PerView (Vertex)
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[3].Descriptor.ShaderRegister = 0;

		descriptionRootSignature.pParameters = rootParameters;
		descriptionRootSignature.NumParameters = _countof(rootParameters);

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = staticSamplers[0].AddressV = staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = 0;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptionRootSignature.pStaticSamplers = staticSamplers;
		descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob, errorBlob;
		hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		assert(SUCCEEDED(hr));
		hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignatures_[static_cast<int>(PipelineType::kGPUParticle)]));
		assert(SUCCEEDED(hr));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = rootSignatures_[static_cast<int>(PipelineType::kGPUParticle)].Get();

		D3D12_INPUT_ELEMENT_DESC inputElementDescs[2] = {};
		inputElementDescs[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT };
		inputElementDescs[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT };
		psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };

		psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
		psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

		psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		psoDesc.DepthStencilState.DepthEnable = FALSE;
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		for (int i = 0; i < static_cast<int>(BlendMode::kCount); ++i) {
			BlendMode blendMode = static_cast<BlendMode>(i);
			SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);

			ID3D12PipelineState* pipelineState = nullptr;
			hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
			assert(SUCCEEDED(hr));

			pipelineStates_[static_cast<int>(PipelineType::kGPUParticle)][i].Attach(pipelineState);
		}
	}
}