#pragma once
#include <string>
#include <vector>
#include <array>
#include <memory>

#include <d3d12.h>
#include <wrl.h>
#include "externals/nlohmann/json_fwd.hpp"

namespace EwanEngine {

	//=============================================================================
	// パイプラインの種類とブレンド
	//=============================================================================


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

	//=============================================================================
	// 描画パイプラインの置き場所
	//=============================================================================


	/// <summary>
	/// 描画パイプライン（ルートシグネチャと PSO）の置き場所。**中身はエンジンの shaders/pipelines.json が決めます。**
	/// </summary>
	/// <remarks>
	/// シェーダを足すときは C++ を書かず、pipelines.json に1つ足して名前で引いてください（`GetPipelineState("名前", blend)`）。
	/// ルートシグネチャとシェーダは読み込みのときに作り、PSO は「名前 × ブレンド」で初めて要るときに作ってキャッシュします。
	/// `PipelineType` の列挙は、前からある呼び出し口のための名前の別名です。
	/// </remarks>
	class GraphicsPipeline {
	public:
		// --- 初期化・終了 ---
		static GraphicsPipeline* GetInstance();

		GraphicsPipeline(const GraphicsPipeline&) = delete;
		GraphicsPipeline& operator=(const GraphicsPipeline&) = delete;

		/// <summary>pipelines.json を読み、ルートシグネチャとシェーダを作ります</summary>
		void Initialize(ID3D12Device* device);
		void Finalize();

		// --- パイプラインを引く ---
		ID3D12RootSignature* GetRootSignature(PipelineType type) const;
		/// <summary>無いブレンドを頼まれたら nullptr（表の "blends" に無い）</summary>
		ID3D12PipelineState* GetPipelineState(PipelineType type, BlendMode blendMode = BlendMode::kNormal) const;

		/// <summary>表の名前で引く版。表に無ければ nullptr</summary>
		ID3D12RootSignature* GetRootSignature(const std::string& name) const;
		ID3D12PipelineState* GetPipelineState(const std::string& name, BlendMode blendMode = BlendMode::kNormal) const;

	private:
		struct Entry;

		GraphicsPipeline();
		~GraphicsPipeline();

		// --- 表を読む・探す・PSO を作る ---
		void Load(const std::string& name, const nlohmann::json& desc);
		Entry* Find(const std::string& name) const;
		ID3D12PipelineState* GetOrCreatePso(Entry& entry, BlendMode blendMode) const;

		// --- 表 ---
		ID3D12Device* device_ = nullptr;
		std::vector<std::unique_ptr<Entry>> entries_;
		/// <summary>列挙 → 表の行（毎回名前で探さないように）</summary>
		std::array<Entry*, static_cast<size_t>(PipelineType::kCount)> byType_{};
	};
}