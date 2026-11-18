#include "GraphicsPipeline.h"

#include <array>
#include <cassert>
#include <cfloat>
#include <fstream>

#include "externals/nlohmann/json.hpp"

#include "Base/GpuCheck.h"
#include "ShaderCompiler.h"
#include "Base/AssetPath.h"
#include "Base/DirectXCommon.h"
#include "Base/Logger.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具（ブレンドと表の文字の読み方）
	//=============================================================================


	// ===== ブレンドの決まりを描画先の設定に入れる =====
	// 各ブレンドモードにおけるレンダーターゲットのブレンド設定を適用するヘルパー関数
	void SetBlendState(D3D12_RENDER_TARGET_BLEND_DESC& blendDesc, BlendMode blendMode) {
		// 書くのは RGB だけ（a は書かない。描画先の a を不透明のまま保つため。Graphics/CLAUDE.md の「自分の描画先を ImGui に出す」）
		blendDesc.RenderTargetWriteMask =
			D3D12_COLOR_WRITE_ENABLE_RED |
			D3D12_COLOR_WRITE_ENABLE_GREEN |
			D3D12_COLOR_WRITE_ENABLE_BLUE;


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

	namespace {
		using nlohmann::json;

		/// <summary>列挙 → 表の名前。今までの GetPipelineState(PipelineType) を、表を引く形でそのまま使えるように</summary>
		constexpr std::array kPipelineNames = {
			"Object3d", "Cloth3d", "Sprite", "WaveSprite", "Particle2D",
			"Skinning", "Skybox", "GPUParticle", "CopyImage", "Grayscale",
		};
		static_assert(kPipelineNames.size() == static_cast<size_t>(PipelineType::kCount), "PipelineType と名前の数を揃えてください");

		// ===== 見えるシェーダの名前を読む =====
		D3D12_SHADER_VISIBILITY ParseVisibility(const std::string& s) {
			if (s == "vertex") { return D3D12_SHADER_VISIBILITY_VERTEX; }
			if (s == "pixel") { return D3D12_SHADER_VISIBILITY_PIXEL; }
			return D3D12_SHADER_VISIBILITY_ALL;
		}

		// ===== サンプラーの絞り方の名前を読む =====
		D3D12_FILTER ParseFilter(const std::string& s) {
			if (s == "anisotropic") { return D3D12_FILTER_ANISOTROPIC; }
			if (s == "point") { return D3D12_FILTER_MIN_MAG_MIP_POINT; }
			return D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		}

		// ===== テクスチャの端の扱いの名前を読む =====
		D3D12_TEXTURE_ADDRESS_MODE ParseAddress(const std::string& s) {
			if (s == "clamp") { return D3D12_TEXTURE_ADDRESS_MODE_CLAMP; }
			if (s == "mirror") { return D3D12_TEXTURE_ADDRESS_MODE_MIRROR; }
			return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		}

		// ===== 頂点の値の形の名前を読む =====
		DXGI_FORMAT ParseFormat(const std::string& s) {
			if (s == "float4") { return DXGI_FORMAT_R32G32B32A32_FLOAT; }
			if (s == "float3") { return DXGI_FORMAT_R32G32B32_FLOAT; }
			if (s == "float2") { return DXGI_FORMAT_R32G32_FLOAT; }
			if (s == "float") { return DXGI_FORMAT_R32_FLOAT; }
			if (s == "int4") { return DXGI_FORMAT_R32G32B32A32_SINT; }
			if (s == "uint4") { return DXGI_FORMAT_R32G32B32A32_UINT; }
			return DXGI_FORMAT_UNKNOWN;
		}

		// ===== 裏面を描かない向きの名前を読む =====
		D3D12_CULL_MODE ParseCull(const std::string& s) {
			if (s == "front") { return D3D12_CULL_MODE_FRONT; }
			if (s == "none") { return D3D12_CULL_MODE_NONE; }
			return D3D12_CULL_MODE_BACK;
		}

		// ===== ブレンドの名前を読む =====
		BlendMode ParseBlendName(const std::string& s) {
			if (s == "none") { return BlendMode::kNone; }
			if (s == "add") { return BlendMode::kAdd; }
			if (s == "subtract") { return BlendMode::kSubtract; }
			if (s == "multiply") { return BlendMode::kMultiply; }
			if (s == "screen") { return BlendMode::kScreen; }
			return BlendMode::kNormal;
		}
	}

	//=============================================================================
	// 表の1行
	//=============================================================================


	/// <summary>表の1行ぶん。ルートシグネチャとシェーダは読んだときに作り、PSO はブレンドごとに要るときに作る</summary>
	struct GraphicsPipeline::Entry {
		std::string name;
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;
		Microsoft::WRL::ComPtr<IDxcBlob> vs;
		Microsoft::WRL::ComPtr<IDxcBlob> ps;
		/// <summary>入力レイアウトの文字列（SemanticName が指す先）を持っておく</summary>
		std::vector<std::string> semantics;
		std::vector<D3D12_INPUT_ELEMENT_DESC> inputLayout;
		D3D12_CULL_MODE cull = D3D12_CULL_MODE_BACK;
		bool depthEnable = true;
		bool depthWrite = true;
		/// <summary>作ってよいブレンド（表に無いものを頼まれたら作らずに nullptr）</summary>
		std::array<bool, static_cast<size_t>(BlendMode::kCount)> allowedBlends{};
		/// <summary>描画先の形式（[0] 画面の絵、[1] HDR のゲームの絵）× ブレンド</summary>
		std::array<std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, static_cast<size_t>(BlendMode::kCount)>, 2> pso;
	};

	//=============================================================================
	// 初期化
	//=============================================================================


	// ===== 作る =====
	GraphicsPipeline::GraphicsPipeline() = default;

	// ===== 壊す =====
	GraphicsPipeline::~GraphicsPipeline() = default;

	// ===== 1つだけの置き場所 =====
	GraphicsPipeline* GraphicsPipeline::GetInstance() {
		static GraphicsPipeline instance;
		return &instance;
	}

	// ===== pipelines.json を読んで全部の行を作る =====
	void GraphicsPipeline::Initialize(ID3D12Device* device) {
		device_ = device;
		entries_.clear();
		byType_.fill(nullptr);

		// --- 表のファイルを読む ---
		const std::string path = EngineAsset("shaders/pipelines.json");
		std::ifstream file(path);
		const json root = file.is_open() ? json::parse(file, nullptr, false) : json();
		if (root.is_discarded() || !root.is_object()) {
			ReportProblem("[GPU] cannot read " + path + "\n");
			assert(false && "shaders/pipelines.json が読めません");
			return;
		}
		// --- 1行ずつ作る ---
		// value() はコピーを返すので、範囲 for の前に受ける
		const json pipelines = root.value("pipelines", json::object());
		for (const auto& [name, desc] : pipelines.items()) {
			if (!desc.is_object()) { continue; }
			// "requires": "raytracing" のものは、レイトレが使えない GPU では作らない（使う側は無ければ普通の版で描く）
			if (desc.value("requires", std::string()) == "raytracing" && !DirectXCommon::GetInstance()->IsRaytracingSupported()) {
				Log("[GPU] pipeline '" + name + "' skipped (needs raytracing)\n");
				continue;
			}
			Load(name, desc);
		}
		// --- 列挙から行を引けるようにする ---
		for (size_t i = 0; i < kPipelineNames.size(); ++i) {
			byType_[i] = Find(kPipelineNames[i]);
			if (!byType_[i]) { Log(std::string("[GPU] pipeline '") + kPipelineNames[i] + "' is missing in pipelines.json\n"); }
		}
	}

	//=============================================================================
	// 表を読む・探す
	//=============================================================================


	// ===== 表の1行を読んでシェーダとルートシグネチャを作る =====
	void GraphicsPipeline::Load(const std::string& name, const nlohmann::json& desc) {
		// --- シェーダ ---
		auto entry = std::make_unique<Entry>();
		entry->name = name;
		ShaderCompiler* compiler = ShaderCompiler::GetInstance();
		const auto shaderPath = [](const std::string& file) { return EngineAssetW(L"shaders/" + ConvertString(file)); };
		// 版は既定で 6.0。RayQuery（シェーダの中のレイトレ）は 6.5 から。"defines" は #ifdef の切り替え
		std::vector<std::wstring> defines;
		for (const json& d : desc.value("defines", json::array())) {
			if (d.is_string()) { defines.push_back(ConvertString(d.get<std::string>())); }
		}
		const std::wstring vsProfile = ConvertString(desc.value("vsProfile", std::string("vs_6_0")));
		const std::wstring psProfile = ConvertString(desc.value("psProfile", std::string("ps_6_0")));
		entry->vs = compiler->Compile(shaderPath(desc.value("vs", std::string())), vsProfile.c_str(), defines);
		entry->ps = compiler->Compile(shaderPath(desc.value("ps", std::string())), psProfile.c_str(), defines);

		// --- 入力レイアウト ---
		const json layout = desc.value("inputLayout", json::array());
		entry->semantics.reserve(layout.size()); // SemanticName が指す先を動かさない
		for (const json& e : layout) {
			entry->semantics.push_back(e.value("semantic", std::string()));
			D3D12_INPUT_ELEMENT_DESC element{};
			element.SemanticName = entry->semantics.back().c_str();
			element.Format = ParseFormat(e.value("format", std::string("float4")));
			element.InputSlot = e.value("slot", 0u);
			element.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
			entry->inputLayout.push_back(element);
		}

		// --- ルートシグネチャ。"srv" は1枚ぶんのディスクリプタテーブル ---
		const json params = desc.value("rootParameters", json::array());
		std::vector<D3D12_DESCRIPTOR_RANGE> ranges(params.size());
		std::vector<D3D12_ROOT_PARAMETER> rootParameters(params.size());
		for (size_t i = 0; i < params.size(); ++i) {
			const json& p = params[i];
			const std::string type = p.value("type", std::string("cbv"));
			D3D12_ROOT_PARAMETER& rp = rootParameters[i];
			rp.ShaderVisibility = ParseVisibility(p.value("visibility", std::string("all")));
			if (type == "cbv") {
				rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
				rp.Descriptor.ShaderRegister = p.value("register", 0u);
			} else if (type == "srvRoot") {
				// ディスクリプタを介さず GPU のアドレスで渡す SRV（レイトレの形 TLAS はこれで渡す）
				rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
				rp.Descriptor.ShaderRegister = p.value("register", 0u);
			} else {
				ranges[i].RangeType = type == "uav" ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
				ranges[i].NumDescriptors = p.value("count", 1u);
				ranges[i].BaseShaderRegister = p.value("register", 0u);
				ranges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
				rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
				rp.DescriptorTable.pDescriptorRanges = &ranges[i];
				rp.DescriptorTable.NumDescriptorRanges = 1;
			}
		}
		// --- 決まったサンプラー ---
		const json samplerDescs = desc.value("samplers", json::array());
		std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
		for (const json& s : samplerDescs) {
			D3D12_STATIC_SAMPLER_DESC sampler{};
			sampler.Filter = ParseFilter(s.value("filter", std::string("linear")));
			sampler.MaxAnisotropy = sampler.Filter == D3D12_FILTER_ANISOTROPIC ? 16 : 0;
			sampler.AddressU = sampler.AddressV = sampler.AddressW = ParseAddress(s.value("address", std::string("wrap")));
			sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			sampler.MaxLOD = D3D12_FLOAT32_MAX;
			sampler.ShaderRegister = s.value("register", 0u);
			sampler.ShaderVisibility = ParseVisibility(s.value("visibility", std::string("pixel")));
			samplers.push_back(sampler);
		}
		// --- ルートシグネチャを作る ---
		D3D12_ROOT_SIGNATURE_DESC rootDesc{};
		// 頂点を入力から読まない（全画面の三角形をシェーダが作る）ものは、入力レイアウトの許可を付けない
		rootDesc.Flags = entry->inputLayout.empty() ? D3D12_ROOT_SIGNATURE_FLAG_NONE : D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		rootDesc.pParameters = rootParameters.data();
		rootDesc.NumParameters = static_cast<UINT>(rootParameters.size());
		rootDesc.pStaticSamplers = samplers.data();
		rootDesc.NumStaticSamplers = static_cast<UINT>(samplers.size());
		Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
		Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;
		const HRESULT hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
		if (FAILED(hr) && errorBlob) {
			ReportProblem("[GPU] root signature of '" + name + "': " + static_cast<const char*>(errorBlob->GetBufferPointer()) + "\n");
		}
		EW_CHECK_HR(hr);
		EW_CHECK_HR(device_->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&entry->rootSignature)));

		// --- ラスタライザ・深度・作ってよいブレンド ---
		entry->cull = ParseCull(desc.value("cull", std::string("back")));
		const std::string depth = desc.value("depth", std::string("readwrite"));
		entry->depthEnable = depth != "off";
		entry->depthWrite = depth == "readwrite";
		const json blends = desc.value("blends", json("all"));
		if (blends.is_string() && blends.get<std::string>() == "all") {
			for (bool& allowed : entry->allowedBlends) { allowed = true; }
		} else if (blends.is_array()) {
			for (const json& b : blends) {
				if (b.is_string()) { entry->allowedBlends[static_cast<int>(ParseBlendName(b.get<std::string>()))] = true; }
			}
		}
		entries_.push_back(std::move(entry));
	}

	// ===== 名前で行を探す =====
	GraphicsPipeline::Entry* GraphicsPipeline::Find(const std::string& name) const {
		for (const auto& entry : entries_) {
			if (entry->name == name) { return entry.get(); }
		}
		return nullptr;
	}

	//=============================================================================
	// パイプラインを引く
	//=============================================================================


	// ===== PSO を引く（無ければ作る） =====
	ID3D12PipelineState* GraphicsPipeline::GetOrCreatePso(Entry& entry, BlendMode blendMode) const {
		// --- 作ってあればそれを返す ---
		const int b = static_cast<int>(blendMode);
		// PSO は描画先の色の形式も決めている。今の描画先に合わせて選ぶ（同じパイプラインを HDR の絵にも画面の絵にも描ける）
		const DXGI_FORMAT format = DirectXCommon::GetInstance()->GetRenderTargetFormat();
		const int f = format == DirectXCommon::kSceneColorFormat ? 1 : 0;
		if (entry.pso[f][b]) { return entry.pso[f][b].Get(); }
		if (!entry.allowedBlends[b]) { return nullptr; }

		// --- PSO を作る ---
		// 初めて要るときに作る（全部の組み合わせを起動時に作らない）
		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
		psoDesc.pRootSignature = entry.rootSignature.Get();
		psoDesc.InputLayout = { entry.inputLayout.data(), static_cast<UINT>(entry.inputLayout.size()) };
		psoDesc.VS = { entry.vs->GetBufferPointer(), entry.vs->GetBufferSize() };
		psoDesc.PS = { entry.ps->GetBufferPointer(), entry.ps->GetBufferSize() };
		psoDesc.RasterizerState.CullMode = entry.cull;
		psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		psoDesc.DepthStencilState.DepthEnable = entry.depthEnable ? TRUE : FALSE;
		if (entry.depthEnable) {
			psoDesc.DepthStencilState.DepthWriteMask = entry.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
			psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
			psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		}
		psoDesc.NumRenderTargets = 1;
		psoDesc.RTVFormats[0] = f == 1 ? DirectXCommon::kSceneColorFormat : DirectXCommon::kDisplayFormat;
		psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDesc.SampleDesc.Count = 1;
		psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
		SetBlendState(psoDesc.BlendState.RenderTarget[0], blendMode);
		EW_CHECK_HR(device_->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&entry.pso[f][b])));
		return entry.pso[f][b].Get();
	}

	// ===== 列挙でルートシグネチャを引く =====
	ID3D12RootSignature* GraphicsPipeline::GetRootSignature(PipelineType type) const {
		const Entry* entry = byType_[static_cast<int>(type)];
		return entry ? entry->rootSignature.Get() : nullptr;
	}

	// ===== 列挙で PSO を引く =====
	ID3D12PipelineState* GraphicsPipeline::GetPipelineState(PipelineType type, BlendMode blendMode) const {
		Entry* entry = byType_[static_cast<int>(type)];
		return entry ? GetOrCreatePso(*entry, blendMode) : nullptr;
	}

	// ===== 名前でルートシグネチャを引く =====
	ID3D12RootSignature* GraphicsPipeline::GetRootSignature(const std::string& name) const {
		const Entry* entry = Find(name);
		return entry ? entry->rootSignature.Get() : nullptr;
	}

	// ===== 名前で PSO を引く =====
	ID3D12PipelineState* GraphicsPipeline::GetPipelineState(const std::string& name, BlendMode blendMode) const {
		Entry* entry = Find(name);
		return entry ? GetOrCreatePso(*entry, blendMode) : nullptr;
	}

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== 全部の行を手放す =====
	void GraphicsPipeline::Finalize() {
		byType_.fill(nullptr);
		entries_.clear();
		device_ = nullptr;
	}
}