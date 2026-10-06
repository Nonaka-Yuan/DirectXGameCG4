#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <string>
#include <vector>

namespace EwanEngine {
	enum class PipelineType {
		kObject3d,    // 3Dモデル用
		kCloth3d,     // 3DCloth用
		kSprite,      // 2Dスプライト用
		kWaveSprite,  // 波スプライト用
		kParticle2D,  // 2Dパーティクル用
		kSkinning,    // スキニング用
		kSkybox,      // スカイボックス用
		kGPUParticle, // GPU(Compute Shader)パーティクル用
		kCopyImage,   // 全画面コピー（ポストエフェクト素通し）用
		kGrayscale,   // 全画面グレースケール用
		kCount        // 種類の数
	};

	enum class BlendMode {
		kNone,
		kNormal,
		kAdd,
		kSubtract,
		kMultiply,
		kScreen,
		kCount
	};

	class GraphicsPipeline {
	public:
		// シングルトンインスタンスの取得
		static GraphicsPipeline* GetInstance();

		// コピー・代入を禁止（シングルトンの安全性を保証）
		GraphicsPipeline(const GraphicsPipeline&) = delete;
		GraphicsPipeline& operator=(const GraphicsPipeline&) = delete;
		GraphicsPipeline(GraphicsPipeline&&) = delete;
		GraphicsPipeline& operator=(GraphicsPipeline&&) = delete;

		// パイプライン全体の生成（RootSignatureとPipelineStateをセットで作る）
		void Initialize(ID3D12Device* device);

		// Getter
		ID3D12RootSignature* GetRootSignature(PipelineType type) const { return rootSignatures_[static_cast<int>(type)].Get(); };

		ID3D12PipelineState* GetPipelineState(
			PipelineType type,
			BlendMode blendMode = BlendMode::kNormal
		) const {
			return pipelineStates_[static_cast<int>(type)][static_cast<int>(blendMode)].Get();
		}

		void Finalize();

	private:
		GraphicsPipeline() = default;
		~GraphicsPipeline() = default;

		// 各ブレンドモードごとのパイプラインステート配列
		Microsoft::WRL::ComPtr<ID3D12PipelineState>
			pipelineStates_[static_cast<int>(PipelineType::kCount)][static_cast<int>(BlendMode::kCount)];

		// 各パイプライン用ルートシグネチャ配列
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignatures_[static_cast<int>(PipelineType::kCount)];

		// 作成用の内部関数
		void CreateObject3dPipeline(ID3D12Device* device);
		void CreateCloth3dPipeline(ID3D12Device* device);
		void CreateSpritePipeline(ID3D12Device* device);
		void CreateWaveSpritePipeline(ID3D12Device* device);
		void CreateParticle2DPipeline(ID3D12Device* device);
		void CreateSkinningPipeline(ID3D12Device* device);
		void CreateSkyboxPipeline(ID3D12Device* device);
		void CreateGPUParticlePipeline(ID3D12Device* device);

		/// <summary>
		/// 全画面へPixelShaderをかけるパイプラインを作ります（頂点バッファ無し・深度無し）。
		/// </summary>
		/// <remarks>
		/// Fullscreen処理は数多く使われる一方、変えるべきは PixelShader だけなので、
		/// 頂点シェーダとルートシグネチャの形は共通のままPSだけ差し替えて生成します。
		/// </remarks>
		void CreateFullscreenPipeline(ID3D12Device* device, PipelineType type, const std::wstring& pixelShaderPath);
	};
}