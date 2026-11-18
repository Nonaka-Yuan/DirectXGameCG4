#pragma once
#include <d3d12.h>

namespace EwanEngine {

	//=============================================================================
	// ポストエフェクトの種類
	//=============================================================================


	/// <summary>画面全体にかけるポストエフェクトの種類</summary>
	enum class PostEffectType {
		kNone,      // 効果なし（RenderTextureの内容をそのまま書き出す）
		kGrayscale, // 輝度によるグレースケール
		kCount
	};

	//=============================================================================
	// 全画面1パスのポストエフェクト
	//=============================================================================


	/// <summary>
	/// RenderTextureの内容に対して、全画面1パスのPixelShaderをかけるクラス。
	/// </summary>
	/// <remarks>
	/// 頂点バッファもInputLayoutも持ちません。Fullscreen.VS.hlsl が SV_VertexID から
	/// 画面を覆う三角形を組み立てるため、呼び出し側は「入力SRVを渡して3頂点描く」だけで済みます。
	/// 出力先は呼び出し前にバインドされているRTVなので、
	/// RenderTextureへ描くのかSwapchainへ描くのかはこのクラスの関知しないところです。
	/// </remarks>
	class PostEffect {
	public:
		/// <summary>シングルトンインスタンスを取得します。</summary>
		static PostEffect* GetInstance();

		/// <summary>現在選択中の効果で、入力テクスチャを1パス描きます。</summary>
		/// <param name="srcSRV">入力となるRenderTextureのSRV（GPUハンドル）</param>
		void Draw(D3D12_GPU_DESCRIPTOR_HANDLE srcSRV);

		/// <summary>効果を明示指定して描きます（Swapchainへの素通しコピーなどで使います）。</summary>
		void Draw(PostEffectType type, D3D12_GPU_DESCRIPTOR_HANDLE srcSRV);

		/// <summary>かける効果を切り替えます。</summary>
		void SetEffect(PostEffectType type) { effect_ = type; }

		/// <summary>現在かかっている効果を取得します。</summary>
		PostEffectType GetEffect() const { return effect_; }

		/// <summary>効果を切り替えるデバッグ用パネル（Releaseでは何もしません）。</summary>
		void DrawImGui();

	private:
		PostEffect() = default;
		~PostEffect() = default;
		PostEffect(const PostEffect&) = delete;
		PostEffect& operator=(const PostEffect&) = delete;

		PostEffectType effect_ = PostEffectType::kNone;
	};
}
