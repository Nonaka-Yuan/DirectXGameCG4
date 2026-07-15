#pragma once
#include <d3d12.h>
#include <wrl.h>

namespace EwanEngine {
	// コンピュートパイプラインの種類
	enum class ComputePipelineType {
		kSkinning,          // スキニング計算用
		kGPUParticleInit,   // GPUパーティクル初期化用
		kEmitParticle,      // GPUパーティクル放出用（EmitterSphere + Particles UAV）
		kUpdateParticle,    // GPUパーティクル移動更新用（PerFrame(b1) + Particles UAV）
		kCount              // 種類の数
	};

	// コンピュートシェーダー用パイプライン（RootSignature + PSO）を一括管理するクラス
	class ComputePipeline {
	public:
		// シングルトンインスタンスの取得
		static ComputePipeline* GetInstance();

		// コピー・代入を禁止（シングルトンの安全性を保証）
		ComputePipeline(const ComputePipeline&) = delete;
		ComputePipeline& operator=(const ComputePipeline&) = delete;
		ComputePipeline(ComputePipeline&&) = delete;
		ComputePipeline& operator=(ComputePipeline&&) = delete;

		// パイプライン全体の生成（RootSignatureとPipelineStateをセットで作る）
		void Initialize(ID3D12Device* device);

		// Getter
		ID3D12RootSignature* GetRootSignature(ComputePipelineType type) const {
			return rootSignatures_[static_cast<int>(type)].Get();
		}

		ID3D12PipelineState* GetPipelineState(ComputePipelineType type) const {
			return pipelineStates_[static_cast<int>(type)].Get();
		}

		void Finalize();

	private:
		ComputePipeline() = default;
		~ComputePipeline() = default;

		// 各コンピュートパイプライン用ルートシグネチャ／パイプラインステート配列
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignatures_[static_cast<int>(ComputePipelineType::kCount)];
		Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineStates_[static_cast<int>(ComputePipelineType::kCount)];

		// 作成用の内部関数
		void CreateSkinningComputePipeline(ID3D12Device* device);
		void CreateGPUParticleInitComputePipeline(ID3D12Device* device);
		void CreateEmitParticleComputePipeline(ID3D12Device* device);
		void CreateUpdateParticleComputePipeline(ID3D12Device* device);
	};
}
