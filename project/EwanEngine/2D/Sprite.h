#pragma once
#include <array>
#include <memory>
#include <string>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/FrameConstant.h"
#include "3D/ObjectColor.h"
#include "3D/WorldTransform.h"  
#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"

namespace EwanEngine {
	/// <summary>
	/// 2Dスプライトの生成および描画を管理するクラス。
	/// 通常の四角形スプライトだけでなく、三角形スプライトの生成や、
	/// 水面などの波エフェクト（WaveSprite）に対応したマテリアル更新機能を持ちます。
	/// </summary>
	class Sprite {
	public:

		// --- GPU に送る形 ---
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
		};

		struct Material {
			MyMath::Vector4 color;
			MyMath::Matrix4x4 uvTransform;
			float time;
			float waveAmplitudeY; // Y用の振れ幅
			float waveFrequencyY; // Y用の細かさ
			float waveAmplitudeX; // X用の振れ幅
			float waveFrequencyX; // X用の細かさ
			float waterTopY;      // 水面の上端ピクセルY座標 (例: 360.0f)
			float isReflection;   // 1.0f なら反射、0.0f なら屈折
			float padding;        // 16バイト境界合わせ用
		};

		struct TransformationMatrix {
			MyMath::Matrix4x4 WVP;
		};

		// --- 作る・初期化 ---
		/// <summary>
		/// 四角形スプライトのインスタンスを生成します。
		/// </summary>
		/// <param name="textureHandle">描画に使用するテクスチャのハンドル</param>
		/// <param name="position">初期配置する2D座標</param>
		/// <returns>生成されたSpriteのユニークポインタ</returns>
		static std::unique_ptr<Sprite> Create(uint32_t textureHandle, MyMath::Vector2 position);

		/// <summary>
		/// 四角形スプライト用の各種リソース（頂点、インデックス、マテリアル等）を初期化します。
		/// </summary>
		/// <param name="textureHandle">描画に使用するテクスチャのハンドル</param>
		void Initialize(uint32_t textureHandle);

		/// <summary>
		/// 三角形スプライトのインスタンスを生成します。
		/// </summary>
		/// <param name="textureHandle">描画に使用するテクスチャのハンドル</param>
		/// <param name="position">初期配置する2D座標</param>
		/// <returns>生成されたSprite（三角形）のユニークポインタ</returns>
		static std::unique_ptr<Sprite> CreateTriangle(uint32_t textureHandle, MyMath::Vector2 position);

		/// <summary>
		/// 三角形スプライト用の各種リソースを初期化します。
		/// </summary>
		/// <param name="textureHandle">描画に使用するテクスチャのハンドル</param>
		void InitializeTriangle(uint32_t textureHandle);

		// --- 更新 ---
		/// <summary>
		/// スクリーン座標モードで更新します（UI向け）。
		/// </summary>
		/// <remarks>
		/// 自身が持つ position_ / rotation_ / scale_ をスクリーン座標系のSRTとして扱い、
		/// アンカーポイントを考慮した頂点計算・マテリアル更新・2D用WVP行列の作成までを行います。
		/// SetPosition / SetRotation / SetScale だけで完結するので、
		/// HUDのように「画面上の座標と角度しか持たないもの」はこちらを使ってください。
		/// </remarks>
		void Update();

		/// <summary>
		/// WorldTransformモードで更新します（親子関係を持たせたい場合向け）。
		/// </summary>
		/// <remarks>
		/// SRTを外部の WorldTransform に委ねます。parent_ を使った階層構造を組みたい場合や、
		/// 3D側のトランスフォームをそのまま流し込みたい場合に使います。
		/// 自身の position_ / rotation_ / scale_ は無視されます。
		/// </remarks>
		/// <param name="transform">位置・回転・拡縮を持つワールドトランスフォーム</param>
		void Update(const WorldTransform& transform);

		// --- 描画 ---
		/// <summary>
		/// スプライト描画前の共通コマンド（プリミティブトポロジの設定など）を発行します。
		/// </summary>
		static void PreDraw();

		/// <summary>
		/// スプライト描画後の処理を行います（現在は空の実装）。
		/// </summary>
		static void PostDraw();

		/// <summary>
		/// 描き先の大きさ（画素）を決める。0 なら画面（GraphicsDevice の幅・高さ）。自分の描き先へ描くとき（UI パネルのプレビュー）に使い、終わったら 0 に戻す
		/// </summary>
		static void SetTargetSize(float width, float height);

		/// <summary>
		/// 指定されたテクスチャインデックスを使用して、スプライトを描画します。
		/// </summary>
		/// <param name="textureIndex">使用するテクスチャのインデックス番号</param>
		void Draw(uint32_t textureIndex);

		/// <summary>テクスチャの番号ではなく、SRV の GPU ハンドルで描く（ゲームの絵など、TextureManager に無い絵。普通の Sprite のパイプライン）</summary>
		void DrawSrv(D3D12_GPU_DESCRIPTOR_HANDLE srvHandle);

		/// <summary>
		/// 特殊なパイプライン（複数のテクスチャ等）向けに、ハンドルを直接指定して描画を行います。
		/// </summary>
		/// <param name="srvHandle">メインで使用するSRVのGPUハンドル</param>
		/// <param name="myTextureIndex">自身のテクスチャインデックス（RootParameter[3]用）</param>
		void DrawWithHandle(D3D12_GPU_DESCRIPTOR_HANDLE srvHandle, uint32_t myTextureIndex);

		// --- セッター・ゲッター ---
		void SetPosition(const MyMath::Vector2& position) { position_ = position; }
		const MyMath::Vector2& GetPosition() const { return position_; }

		void SetSize(const MyMath::Vector2& size) { size_ = size; }
		const MyMath::Vector2& GetSize() const { return size_; }

		void SetRotation(float rotation) { rotation_ = rotation; }
		float GetRotation() const { return rotation_; }

		void SetScale(const MyMath::Vector2& scale) { scale_ = scale; }
		const MyMath::Vector2& GetScale() const { return scale_; }

		void SetAnchorPoint(const MyMath::Vector2& anchorPoint) { anchorPoint_ = anchorPoint; }
		const MyMath::Vector2& GetAnchorPoint() const { return anchorPoint_; }

		// --- 色 ---
		/// <summary>
		/// スプライト全体の色をObjectColor形式で設定します。
		/// </summary>
		/// <param name="objectColor">適用するオブジェクトカラー</param>
		void SetColor(const EwanEngine::ObjectColor& objectColor);

		/// <summary>
		/// スプライト全体の色をVector4形式で設定します。
		/// </summary>
		/// <param name="color">適用するRGBAカラー</param>
		void SetColor(const MyMath::Vector4& color);

		// --- UVTransform関連 ---
		void SetUVTranslate(const MyMath::Vector2& translate) { uvTranslate_ = translate; }
		const MyMath::Vector2& GetUVTranslate() const { return uvTranslate_; }

		void SetUVScale(const MyMath::Vector2& scale) { uvScale_ = scale; }
		const MyMath::Vector2& GetUVScale() const { return uvScale_; }

		void SetUVRotation(float rotation) { uvRotation_ = rotation; }
		float GetUVRotation() const { return uvRotation_; }

		// --- UVの切り出し設定 ---
		void SetTexBase(const MyMath::Vector2& texBase) { texBase_ = texBase; }
		const MyMath::Vector2& GetTexBase() const { return texBase_; }

		void SetTexSize(const MyMath::Vector2& texSize) { texSize_ = texSize; }
		const MyMath::Vector2& GetTexSize() const { return texSize_; }

		void SetPipelineType(PipelineType type) { pipelineType_ = type; }

		// --- 波（WaveSprite）の値 ---
		void SetTime(float time) { time_ = time; }
		void SetWaveAmplitudeY(float amplitude) { waveAmplitudeY_ = amplitude; }
		void SetWaveFrequencyY(float frequency) { waveFrequencyY_ = frequency; }
		void SetWaveAmplitudeX(float amplitude) { waveAmplitudeX_ = amplitude; }
		void SetWaveFrequencyX(float frequency) { waveFrequencyX_ = frequency; }

		void SetWaterTopY(float y) { waterTopY_ = y; }

		/// <summary>
		/// 水面の反射・屈折モードを設定します。
		/// </summary>
		/// <param name="isReflection">trueなら反射(1.0f)、falseなら屈折(0.0f)として設定</param>
		void SetIsReflection(bool isReflection) { isReflection_ = isReflection ? 1.0f : 0.0f; }

		float GetWaveAmplitudeY() const { return waveAmplitudeY_; }
		float GetWaveFrequencyY() const { return waveFrequencyY_; }
		float GetWaveAmplitudeX() const { return waveAmplitudeX_; }
		float GetWaveFrequencyX() const { return waveFrequencyX_; }

		float GetWaterTopY() const { return waterTopY_; }
		float GetReflection() const { return isReflection_; }

	private:

		// --- 置き方と見た目の値 ---
		MyMath::Vector2 position_ = { 0.0f, 0.0f };
		MyMath::Vector2 size_ = { 100.0f, 100.0f };
		MyMath::Vector2 anchorPoint_ = { 0.5f, 0.5f };
		float rotation_ = 0.0f;
		MyMath::Vector2 scale_ = { 1.0f, 1.0f };
		MyMath::Vector2 texBase_ = { 0.0f, 0.0f };
		MyMath::Vector2 texSize_ = { 1.0f, 1.0f };
		std::unique_ptr<ObjectColor> objectColor_;

		MyMath::Vector2 uvTranslate_ = { 0.0f, 0.0f };
		MyMath::Vector2 uvScale_ = { 1.0f, 1.0f };
		float uvRotation_ = 0.0f;

		PipelineType pipelineType_ = PipelineType::kSprite;
		uint32_t textureHandle_ = 0; // 自分のテクスチャ番号を覚えておく

		uint32_t vertexCount_ = 4;
		uint32_t indexCount_ = 6;

		float time_ = 0.0f;
		float waveAmplitudeY_ = 0.05f;
		float waveFrequencyY_ = 10.0f;
		float waveAmplitudeX_ = 0.05f;
		float waveFrequencyX_ = 10.0f;

		float waterTopY_ = 360.0f; // 水面の上端ピクセルY座標
		float isReflection_ = 1.0f; // 1.0f なら反射、0.0f なら屈折

		// 頂点。CPU 側に持ち、描く直前にそのフレームのリングへ写す（GPU が前のフレームの分を読んでいる間に上書きしない）
		std::array<VertexData, 4> vertices_{};
		D3D12_VERTEX_BUFFER_VIEW UploadVertices() const;

		// インデックスバッファ関連
		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource;
		D3D12_INDEX_BUFFER_VIEW indexBufferView{};

		// マテリアル関連
		FrameConstant<Material> material_;
		Material* materialData = nullptr;

		// 行列関連
		FrameConstant<TransformationMatrix> wvp_;

		// 共通処理（頂点・マテリアル更新）をまとめるヘルパー
		void UpdateVertexAndMaterial(bool useLocalOnlyPosition);
	};
}