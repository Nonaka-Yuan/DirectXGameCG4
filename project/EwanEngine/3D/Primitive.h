#pragma once
#include <memory>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/PerFrameBuffer.h"
#include "Graphics/FrameConstant.h"
#include "3D/ObjectColor.h"
#include "3D/Camera.h"
#include "Graphics/GraphicsPipeline.h"

namespace EwanEngine {

	/// <summary>
	/// リング（円環）やシリンダー（円柱）などの簡易的な3Dプリミティブ形状の生成、アニメーション、描画を管理するクラス。
	/// パーティクル用シェーダーを流用してインスタンシング描画（1インスタンス固定）を行い、
	/// ヒットエフェクトや魔法陣といった演出の表現、およびUVスクロール機能を持ちます。
	/// </summary>
	class Primitive {
	public:
		// --- 型 ---
		/// <summary>
		/// 頂点データ構造体。
		/// </summary>
		struct VertexData {
			MyMath::Vector4 position; /// <summary>3D座標位置</summary>
			MyMath::Vector2 texcoord; /// <summary>テクスチャUV座標</summary>
		};

		/// <summary>
		/// マテリアル定数バッファデータ構造体。
		/// </summary>
		struct Material {
			MyMath::Vector4 color;         /// <summary>ベースRGBAカラー</summary>
			MyMath::Matrix4x4 uvTransform; /// <summary>UV座標変換行列（スクロール用）</summary>
		};

		/// <summary>
		/// インスタンシング用の座標変換行列・カラーデータ構造体。
		/// </summary>
		struct TransformationMatrix {
			MyMath::Matrix4x4 WVP; /// <summary>WVP行列</summary>
			MyMath::Vector4 color; /// <summary>インスタンス毎の色データ（ObjectColorに基づく）</summary>
		};

		/// <summary>
		/// プリミティブが現在どの形状として振る舞っているかを示す列挙型。
		/// </summary>
		enum class ShapeType {
			kRing,     /// <summary>リング（円環）形状</summary>
			kCylinder, /// <summary>シリンダー（円柱）形状</summary>
			kSphere,   /// <summary>球（爆発の膨張など）</summary>
		};

		/// <summary>
		/// リング形状をどの空間・向きに配置するかを指定する列挙型。
		/// </summary>
		enum class RingMode {
			kFlat3D,      /// <summary>XZ平面（地面）に水平に広がる（例: 魔法陣、地面の爆風）</summary>
			kBillboard2D, /// <summary>カメラの正面を常に向き続ける（例: 斬撃の衝撃波、ヒット演出）</summary>
		};

		/// <summary>
		/// リング形状の生成に必要なパラメータ構造体。
		/// </summary>
		struct RingDesc {
			float innerRadius = 0.5f;   /// <summary>内径（内側の半径）</summary>
			float outerRadius = 1.0f;   /// <summary>外径（外側の半径）</summary>
			uint32_t segments = 32;     /// <summary>円周の分割数（多いほど滑らかな円になる）</summary>
			RingMode mode = RingMode::kBillboard2D; /// <summary>配置・ビルボードモード</summary>
		};

		/// <summary>
		/// シリンダー形状の生成に必要なパラメータ構造体。
		/// 上下の半径を変えることで円錐（コーン）の表現にも流用可能です。
		/// </summary>
		struct CylinderDesc {
			float radiusTop = 1.0f;     /// <summary>上面の半径</summary>
			float radiusBottom = 1.0f;  /// <summary>底面の半径</summary>
			float height = 2.0f;        /// <summary>円柱の高さ</summary>
			uint32_t segments = 16;     /// <summary>円周の分割数</summary>
		};

		/// <summary>
		/// 球形状の生成に必要なパラメータ構造体。
		/// </summary>
		/// <remarks>
		/// UVは緯度経度です。**U が経度（1周で0→1）、V が上の極(0)〜下の極(1)**。
		/// 極では横方向が一点に潰れるので、V=0 と V=1 の付近に細かい模様を置かないでください
		/// （地球儀の北極・南極でメルカトル図法が破綻するのと同じことが起きます）。
		///
		/// 加算合成・カリング無し・深度書き込み無しで描くと、表と裏が同じだけ重なるので
		/// **明るさが均一になり、テクスチャが無地だと平らな円と区別がつきません。**
		/// 球に見せるための立体感は、テクスチャの緯度経度方向の模様が担います。
		/// </remarks>
		struct SphereDesc {
			float radius = 1.0f;        /// <summary>半径</summary>
			uint32_t segments = 24;     /// <summary>経度方向の分割数</summary>
			uint32_t rings = 12;        /// <summary>緯度方向の分割数（極から極まで）</summary>
		};

		// --- 作る・初期化 ---
		/// <summary>
		/// リング形状のPrimitiveインスタンスを生成します。
		/// </summary>
		/// <param name="desc">リングの形状設定パラメータ</param>
		/// <param name="textureHandle">適用するテクスチャのハンドル</param>
		/// <returns>生成されたPrimitiveのユニークポインタ</returns>
		static std::unique_ptr<Primitive> CreateRing(const RingDesc& desc, uint32_t textureHandle);

		/// <summary>
		/// シリンダー形状のPrimitiveインスタンスを生成します。
		/// </summary>
		/// <param name="desc">シリンダーの形状設定パラメータ</param>
		/// <param name="textureHandle">適用するテクスチャのハンドル</param>
		/// <returns>生成されたPrimitiveのユニークポインタ</returns>
		static std::unique_ptr<Primitive> CreateCylinder(const CylinderDesc& desc, uint32_t textureHandle);

		/// <summary>
		/// 球形状の Primitive インスタンスを生成します。
		/// </summary>
		/// <param name="desc">球の形状設定パラメータ</param>
		/// <param name="textureHandle">適用するテクスチャのハンドル</param>
		static std::unique_ptr<Primitive> CreateSphere(const SphereDesc& desc, uint32_t textureHandle);

		/// <summary>
		/// リング形状として初期化処理を行います。
		/// </summary>
		/// <param name="desc">リングの形状設定パラメータ</param>
		/// <param name="textureHandle">適用するテクスチャのハンドル</param>
		void Initialize(const RingDesc& desc, uint32_t textureHandle);

		/// <summary>
		/// シリンダー形状として初期化処理を行います。
		/// </summary>
		/// <param name="desc">シリンダーの形状設定パラメータ</param>
		/// <param name="textureHandle">適用するテクスチャのハンドル</param>
		void Initialize(const CylinderDesc& desc, uint32_t textureHandle);

		/// <summary>球形状として初期化処理を行います。</summary>
		void Initialize(const SphereDesc& desc, uint32_t textureHandle);

		// --- 更新・描画 ---
		/// <summary>
		/// 毎フレームの更新処理を行います。
		/// </summary>
		/// <remarks>
		/// UVスクロールの進行や、Play関数によって再生されたアニメーション（スケール・アルファの補間）を駆動します。
		/// </remarks>
		void Update();

		/// <summary>
		/// プリミティブを描画します。
		/// </summary>
		/// <param name="camera">描画に使用するカメラオブジェクト</param>
		void Draw(const Camera& camera);

		// --- 再生 ---
		/// <summary>
		/// 指定した時間をかけてスケールとアルファ値を補間しながらアニメーションを再生します。
		/// </summary>
		/// <param name="durationFrames">アニメーションの総再生時間（フレーム数）</param>
		/// <param name="startScale">開始時のスケール値</param>
		/// <param name="endScale">終了時のスケール値</param>
		/// <param name="startAlpha">開始時のアルファ（透明度）値</param>
		/// <param name="endAlpha">終了時のアルファ（透明度）値</param>
		void Play(int durationFrames, float startScale = 0.5f, float endScale = 2.0f, float startAlpha = 1.0f, float endAlpha = 0.0f);

		/// <summary>
		/// 再生中のアニメーションを途中で止めます。
		/// </summary>
		/// <remarks>
		/// **やり直し（リセット）用です。** 呼び出し側が `IsPlaying()` で描画を
		/// 振り分けている前提なので、止めた次のフレームから描かれなくなります。
		/// </remarks>
		void Stop() {
			isPlaying_ = false;
			finished_ = true;
			elapsedFrames_ = 0;
		}

		/// <summary>
		/// 現在アニメーションが再生中であるかを取得します。
		/// </summary>
		/// <returns>再生中ならtrue、停止中ならfalse</returns>
		bool IsPlaying() const { return isPlaying_; }

		/// <summary>
		/// アニメーションの再生が完了したかを取得します。
		/// </summary>
		/// <returns>完了していればtrue、それ以外はfalse</returns>
		bool IsFinished() const { return finished_; }

		// --- 形と置き方 ---
		/// <summary>
		/// 現在の形状タイプを取得します。
		/// </summary>
		/// <returns>ShapeType（kRing または kCylinder）</returns>
		ShapeType GetShapeType() const { return shapeType_; }

		/// <summary>
		/// リングの配置・ビルボードモードを切り替えます（Ring形状限定）。
		/// </summary>
		/// <param name="mode">設定するRingMode</param>
		/// <remarks>
		/// 形状の並び方が変わるため、内部で頂点バッファとインデックスバッファが再生成されます。
		/// </remarks>
		void SetMode(RingMode mode);

		/// <summary>
		/// 現在のリング配置・ビルボードモードを取得します。
		/// </summary>
		/// <returns>設定されているRingMode</returns>
		RingMode GetMode() const { return ringDesc_.mode; }

		/// <summary>
		/// 3D空間上の位置を設定します。
		/// </summary>
		/// <param name="position">設定する座標</param>
		void SetPosition(const MyMath::Vector3& position) { position_ = position; }

		/// <summary>
		/// 3D空間上の位置を取得します。
		/// </summary>
		/// <returns>現在の位置座標への常時参照</returns>
		const MyMath::Vector3& GetPosition() const { return position_; }

		/// <summary>
		/// 3D回転角（ラジアン）を設定します。
		/// </summary>
		/// <param name="rotation">各軸の回転量</param>
		void SetRotation(const MyMath::Vector3& rotation) { rotation_ = rotation; }

		/// <summary>
		/// スケール値を設定します。
		/// </summary>
		/// <param name="scale">設定する一様スケール倍率</param>
		void SetScale(float scale) { scale_ = scale; }

		/// <summary>
		/// 軸ごとのスケールを設定します。
		/// </summary>
		/// <param name="scale">各軸の倍率</param>
		/// <remarks>
		/// 一様スケール（`SetScale(float)`）に**掛け算で重なります**。
		/// `Play` が動かすのは一様スケールのほうなので、
		/// 「形は軸ごとに決めて、演出で全体を膨らませる」が両立します。
		///
		/// シリンダーはY軸が中心軸なので、ビームのように
		/// **太さと長さを別々に決めたい**ときはここを使ってください
		/// （高さ1・半径1で作っておき、{太さ, 長さ, 太さ} を渡す）。
		/// </remarks>
		void SetScale(const MyMath::Vector3& scale) { scaleVector_ = scale; }

		// --- 見た目 ---
		/// <summary>
		/// UVスクロールの速度を設定します。
		/// </summary>
		/// <param name="speed">1秒あたりのUV移動量</param>
		void SetUVScrollSpeed(const MyMath::Vector2& speed) { uvScrollSpeed_ = speed; }

		/// <summary>
		/// UVスクロールの速度を取得します。
		/// </summary>
		/// <returns>UVスクロール速度への常時参照</returns>
		const MyMath::Vector2& GetUVScrollSpeed() const { return uvScrollSpeed_; }

		/// <summary>
		/// 基準となるカラーを設定します。
		/// </summary>
		/// <param name="color">RGBAカラー</param>
		void SetColor(const MyMath::Vector4& color);

		/// <summary>
		/// 現在設定されているカラーを取得します。
		/// </summary>
		/// <returns>ObjectColorで管理されている、またはベースのRGBAカラー</returns>
		MyMath::Vector4 GetColor() const;

		/// <summary>
		/// 使用するテクスチャのハンドルを直接設定します。
		/// </summary>
		/// <param name="textureHandle">テクスチャハンドル</param>
		void SetTextureHandle(uint32_t textureHandle) { textureHandle_ = textureHandle; }

		/// <summary>
		/// ブレンドモードを設定します。
		/// </summary>
		/// <param name="blendMode">設定するブレンドモード（kAdd, kNormalなど）</param>
		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

		/// <summary>
		/// 現在設定されているブレンドモードを取得します。
		/// </summary>
		/// <returns>ブレンドモード</returns>
		BlendMode GetBlendMode() const { return blendMode_; }

		// --- 作る・壊す ---
		Primitive() = default;
		/// <summary>壊します（インスタンスの配列とその SRV は instancing_ が GPU を待ってから手放します）</summary>
		~Primitive();

	private:
		// --- 形と GPU の物を作る ---
		/// <summary>
		/// 各形状に共通する初期化プロセスのまとめ。
		/// メッシュの生成や、各種DirectX12リソースバッファ・SRVの構築、ObjectColorの初期化を行います。
		/// </summary>
		/// <param name="textureHandle">テクスチャのハンドル番号</param>
		void InitializeCommon(uint32_t textureHandle);

		/// <summary>
		/// 現在の形状タイプに応じてローカルメッシュ（頂点・インデックス配列）を分岐生成します。
		/// </summary>
		void GenerateMesh();

		/// <summary>
		/// リング形状用のメッシュを計算し、配列に展開します。
		/// </summary>
		void GenerateRingMesh();

		/// <summary>
		/// シリンダー形状用のメッシュを計算し、配列に展開します。
		/// </summary>
		void GenerateCylinderMesh();

		/// <summary>球形状用のメッシュを生成します。</summary>
		void GenerateSphereMesh();

		/// <summary>
		/// 頂点バッファリソースを作成し、頂点データをGPUへ転送（コピ―）します。
		/// </summary>
		void CreateVertexResource();

		/// <summary>
		/// インデックスバッファリソースを作成し、インデックスデータをGPUへ転送（コピー）します。
		/// </summary>
		void CreateIndexResource();

		/// <summary>
		/// マテリアルの値を用意します（専用の定数バッファは作らず、描くときにフレームごとのリングへ写します）。
		/// </summary>
		void CreateMaterialResource();

		/// <summary>
		/// インスタンシング用の構造化バッファリソースを作成し、マッピングを行います。
		/// </summary>
		void CreateInstancingResource();

		/// <summary>
		/// インスタンシングバッファ用のShaderResourceView（SRV）を作成・登録します。
		/// </summary>
		void CreateInstancingSRV();

		// --- 描く前の計算 ---
		/// <summary>
		/// マテリアルの定数バッファデータ（主にUVスクロール行列）を更新します。
		/// </summary>
		void UpdateMaterialData();

		/// <summary>
		/// インスタンシングデータ（WVP行列やObjectColorに基づく色）を更新・マッピング領域へ書き込みます。
		/// </summary>
		/// <param name="camera">現在のビュー・プロジェクション計算用カメラ</param>
		void UpdateInstancingData(const Camera& camera);

		/// <summary>
		/// 基準色と現在のアニメーションアルファ値を統合し、ObjectColorクラスを介してGPUへ即時転送します。
		/// </summary>
		void UpdateObjectColor();

		/// <summary>
		/// カメラ情報と自身のトランスフォームから、ワールド行列を計算します（ビルボードの分岐処理を含みます）。
		/// </summary>
		/// <param name="camera">カメラオブジェクト</param>
		/// <returns>計算されたワールド行列</returns>
		MyMath::Matrix4x4 MakeWorldMatrix(const Camera& camera) const;

		/// <summary>
		/// ワールド、ビュー、プロジェクションを掛け合わせたWVP行列を算出します。
		/// </summary>
		/// <param name="camera">カメラオブジェクト</param>
		/// <returns>最終的なWVP行列</returns>
		MyMath::Matrix4x4 MakeWVP(const Camera& camera) const;

	private:
		ShapeType shapeType_ = ShapeType::kRing;
		RingDesc ringDesc_;
		CylinderDesc cylinderDesc_;
		SphereDesc sphereDesc_;

		uint32_t textureHandle_ = 0;

		uint32_t vertexCount_ = 0;
		uint32_t indexCount_ = 0;

		std::vector<VertexData> vertices_;
		std::vector<uint32_t> indices_;

		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

		FrameConstant<Material> materialConstant_;
		Material* materialData_ = nullptr;

		static constexpr uint32_t kInstanceCount = 1;
		/// <summary>インスタンスの配列。毎フレーム書き直すのでフレームごとに複製を持つ</summary>
		PerFrameBuffer instancing_;
		TransformationMatrix* instancingData_ = nullptr;

		BlendMode blendMode_ = BlendMode::kAdd;

		MyMath::Vector3 position_ = { 0.0f, 0.0f, 0.0f };
		MyMath::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };
		float scale_ = 1.0f;
		/// <summary>軸ごとのスケール。一様スケールに掛け算で重なる</summary>
		MyMath::Vector3 scaleVector_ = { 1.0f, 1.0f, 1.0f };

		std::unique_ptr<ObjectColor> objectColor_;
		MyMath::Vector4 baseColor_ = { 1.0f, 1.0f, 1.0f, 1.0f };
		float currentAlpha_ = 1.0f;

		bool isPlaying_ = false;
		bool finished_ = true;
		int durationFrames_ = 60;
		int elapsedFrames_ = 0;
		float startScale_ = 1.0f;
		float endScale_ = 1.0f;
		float startAlpha_ = 1.0f;
		float endAlpha_ = 0.0f;

		MyMath::Vector2 uvScrollSpeed_ = { 0.0f, 0.0f };
		MyMath::Vector2 uvOffset_ = { 0.0f, 0.0f };
	};
}