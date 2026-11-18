#pragma once
#include <string>
#include <cstdint>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/FrameConstant.h"
#include "Math/MyMath.h"

namespace EwanEngine {
	class Camera;

	/// <summary>
	/// 背景描画用のスカイボックス (キューブマップ対応) を管理するクラス
	/// </summary>
	/// <remarks>
	/// 3D空間の無限遠に配置される背景を表現するため、内側を向いた立方体メッシュを生成し、
	/// 描画時にはカメラの平行移動成分を無効化したWVP行列を適用します。
	/// </remarks>
	class Skybox {
	public:
		/// <summary>
		/// スカイボックスの初期化を行います。
		/// </summary>
		/// <param name="filePath">読み込むテクスチャのファイルパス</param>
		void Initialize(const std::string& filePath);

		/// <summary>
		/// スカイボックスの描画を実行します。
		/// </summary>
		/// <param name="camera">描画基準となるカメラオブジェクト</param>
		/// <remarks>
		/// 内部でカメラの平行移動をクリアしたビュープロジェクション行列を計算し、
		/// パイプライン(PipelineType::kSkybox)を用いて背景を描画します。
		/// </remarks>
		void Draw(const Camera& camera);

	private:
		/// <summary>
		/// スカイボックス専用の頂点構造体
		/// </summary>
		struct SkyboxVertex {
			/// <summary>頂点座標 (XYZW)</summary>
			MyMath::Vector4 position;
		};

		/// <summary>
		/// 頂点シェーダーに転送する定数バッファ用構造体
		/// </summary>
		struct TransformationMatrix {
			/// <summary>カメラの平行移動を除外したWVP行列</summary>
			MyMath::Matrix4x4 WVP;
		};

		/// <summary>
		/// 立方体メッシュの生成および各D3D12バッファリソースのセットアップを行います。
		/// </summary>
		void CreateMesh();

	private:
		/// <summary>頂点バッファリソース</summary>
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		/// <summary>頂点バッファビュー</summary>
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		/// <summary>インデックスバッファリソース</summary>
		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		/// <summary>インデックスバッファビュー</summary>
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

		/// <summary>行列転送用の定数バッファリソース</summary>
		FrameConstant<TransformationMatrix> wvpConstant_;
		/// <summary>定数バッファのマッピングポインタ</summary>
		TransformationMatrix* wvpData_ = nullptr;

		/// <summary>TextureManagerから取得したテクスチャハンドル</summary>
		uint32_t textureHandle_ = 0;
	};
}