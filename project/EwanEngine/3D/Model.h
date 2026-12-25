#pragma once
#include <vector>
#include <string>
#include <memory>

#include <d3d12.h>
#include <wrl.h>

#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/GpuResource.h"
#include "Base/GraphicsDevice.h"
#include "Base/FrameTimer.h"
#include "Graphics/FrameConstant.h"
#include "Animation/Animator.h"
#include "Animation/Skeleton.h"
// assimp は ModelLoader.cpp だけで使う（公開ヘッダに出すと、Model を使う所すべてに assimp が入る）
struct aiNode;
#include <functional>
#include <span>
#include <array> 
#include <map>

namespace EwanEngine {
	class WorldTransform;
	class Camera;
	class DirectionalLight;
	class PointLight;
	class SpotLight;
	class ObjectColor;
	struct ModelResource;

	//=============================================================================
	// 既定の映り込みの絵
	//=============================================================================


	/// <summary>
	/// 既定の環境マップ（映り込み用キューブマップ）のパス。**エンジンの素材**です。
	/// </summary>
	/// <remarks>
	/// 背景のスカイボックスと同じテクスチャを指しておくことで、機体への映り込みが背景と一致します。
	/// ゲーム側の Skybox::Initialize もこれを渡してください。食い違うと、映り込みだけ別の空になります。
	/// </remarks>
	std::string DefaultEnvironmentMapPath();

	//=============================================================================
	// 材質（テクスチャ・PBR）
	//=============================================================================


	/// <summary>テクスチャの参照（ファイルか、.glb に埋め込まれたバイト列）。path が空なら無し</summary>
	struct TextureSource {
		/// <summary>ファイルのパス。埋め込みのときはキャッシュの鍵（"モデルのパス*0" など）</summary>
		std::string path;
		std::vector<uint8_t> embedded;
		bool Empty() const { return path.empty(); }
	};

	/// <summary>
	/// PBR（金属っぽさ・ざらつき方式）の材質。glTF に書いてある値。ECS の RenderSystem が PBR で描くときに使う
	/// </summary>
	struct PbrMaterialData {
		/// <summary>ファイルに PBR の値が書いてあったか（glTF なら true。OBJ は false で、描く側の既定の値になる）</summary>
		bool fromFile = false;
		/// <summary>色（sRGB）。色のテクスチャ（MaterialData の textureFilePath）に掛ける</summary>
		MyMath::Vector4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		float metallic = 0.0f;
		float roughness = 0.5f;
		/// <summary>自分で光る色（線形・強さ込み）</summary>
		MyMath::Vector3 emissive = { 0.0f, 0.0f, 0.0f };
		/// <summary>glTF の決まりで G にざらつき、B に金属っぽさ</summary>
		TextureSource metallicRoughness;
		TextureSource normal;
		TextureSource emissiveTexture;
		/// <summary>物の影になって暗くなる所（R）</summary>
		TextureSource occlusion;
	};

	/// <summary>1つの材質（色のテクスチャ・UV の拡大・PBR）</summary>
	struct MaterialData {
		/// <summary>PBR の値と、色以外のテクスチャ</summary>
		PbrMaterialData pbr;
		std::string textureFilePath;
		MyMath::Vector3 uvScale = { 1.0f, 1.0f, 1.0f };
		/// <summary>
		/// .glb内に埋め込まれたテクスチャの生バイト列(PNG/JPG等)。
		/// 空でない場合はファイルではなくこのデータから読み込み、textureFilePathはキャッシュキーとして使う。
		/// </summary>
		std::vector<uint8_t> embeddedTexture;
	};

	//=============================================================================
	// 読んだモデルの形（サブメッシュ・ノード）
	//=============================================================================


	/// <summary>連結したインデックスのうち、1つのメッシュが使う範囲と材質</summary>
	struct SubMeshData {
		uint32_t indexOffset = 0; // 連結後indices配列内での開始位置
		uint32_t indexCount = 0;  // このサブメッシュのインデックス数
		MaterialData material;    // このサブメッシュ専用のマテリアル（テクスチャ等）

		/// <summary>
		/// DCC側でのメッシュ名。武器の出し分けなど、名前で引きたい場合に使います。
		/// </summary>
		std::string name;
	};

	/// <summary>ファイルのノードの木（姿勢と子）</summary>
	struct Node {
		MyMath::QuaternionTransform transform;
		MyMath::Matrix4x4 localMatrix;
		MyMath::Matrix4x4 worldMatrix;
		std::string name;
		std::vector<Node> children;
	};

	//=============================================================================
	// スキニング（重み・骨の行列）
	//=============================================================================


	/// <summary>1つの骨が1つの頂点に効く重み</summary>
	struct VertexWeightData {
		float weight;
		uint32_t vertexIndex;
	};

	/// <summary>1つの骨の逆バインド行列と、効く頂点の一覧</summary>
	struct JointWeightData {
		MyMath::Matrix4x4 inverseBindPoseMatrix;
		std::vector<VertexWeightData> vertexWeights;
	};

	const uint32_t kNumMaxInfluence = 4; // 1つの頂点に効く骨の数の上限
	/// <summary>頂点ごとの骨の重みと番号（GPU へ送る形）</summary>
	struct VertexInfluence {
		std::array<float, kNumMaxInfluence> weights;
		std::array<int32_t, kNumMaxInfluence> jointIndices;
	};

	/// <summary>骨1本ぶんの行列（GPU へ送る形。スキニングのパレットの1要素）</summary>
	struct WellForGPU {
		MyMath::Matrix4x4 skeletonSpaceMatrix; // 位置用
		MyMath::Matrix4x4 skeletonSpaceInverseTransposeMatrix; // 法線用
	};

	/// <summary>
	/// 1体ぶんのスキニング状態。
	/// </summary>
	/// <remarks>
	/// 頂点ウェイト（VertexInfluence）は全個体で同じなので、ここではなく ModelResource が持ちます。
	/// ここにあるのは「この機体の現在の姿勢」を表すパレットだけです。
	/// </remarks>
	struct SkinCluster {
		std::vector<MyMath::Matrix4x4> inverseBindPoseMatrices;
		/// <summary>
		/// 骨の行列（パレット）はフレームごとに別の場所に持つ。CPU が次のフレームの姿勢を書いている間も、
		/// GPU は前のフレームの姿勢を読んでいてよいように
		/// </summary>
		struct PaletteCopy {
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			std::span<WellForGPU> mapped;
			std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE> srvHandle;
			uint32_t srvIndex = 0;
		};
		std::array<PaletteCopy, GraphicsDevice::kFramesInFlight> palettes;

		/// <summary>今のフレームで書く・読むもの（SelectFrame で切り替わる）</summary>
		std::span<WellForGPU> mappedPalette;
		std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE> paletteSrvHandle;

		/// <summary>今のフレームのパレットに切り替えます（描く前に毎フレーム）</summary>
		void SelectFrame(uint32_t frameIndex) {
			mappedPalette = palettes[frameIndex].mapped;
			paletteSrvHandle = palettes[frameIndex].srvHandle;
		}
	};

	//=============================================================================
	// 読んだモデル全体
	//=============================================================================


	/// <summary>1つのファイルから読んだ物の全部（頂点・インデックス・サブメッシュ・骨の重み・ノードの木）</summary>
	struct ModelData {
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
			MyMath::Vector3 normal;
		};
		std::map<std::string, JointWeightData> skinClusterData;
		std::vector<VertexData> vertices;       // 全サブメッシュの頂点を連結
		std::vector<uint32_t> indices;          // 全サブメッシュのインデックスを連結（頂点オフセット加算済み）
		std::vector<SubMeshData> subMeshes;     // メッシュごとの範囲・マテリアル
		MaterialData material;                  // 後方互換用（subMeshes[0]と同じ内容が入る）
		Node rootNode;
	};

	//=============================================================================
	// 布（バネ・質点・風）
	//=============================================================================


	// バネの種類
	enum class ConstraintType {
		kStructural, // 構成バネ
		kShear,      // せん断バネ
		kBending     // 曲げバネ
	};

	// シミュレーション方式
	enum class ClothSimType {
		kVerlet, // 速度ベルレ法（質量バネ）
		kPBD,    // Position-Based Dynamics
	};

	// 布の物理パラメータ
	struct ClothParameters {
		float stiffnessBase = 1.0f;      // 基本強度

		float structuralStretch = 1.0f;  // 構成バネの伸び抵抗
		float structuralCompress = 1.0f; // 構成バネの縮み抵抗

		float shearStretch = 1.0f;       // せん断バネの伸び抵抗
		float shearCompress = 1.0f;      // せん断バネの縮み抵抗

		float bendingStretch = 1.0f;     // 曲げバネの伸び抵抗
		float bendingCompress = 1.0f;    // 曲げバネの縮み抵抗

		float damping = 0.98f;       // 空気抵抗（速度の減衰）。1.0で抵抗ゼロ
		int relaxationCount = 5;    // 制約の反復回数。高いほど布全体が硬くなる
		int subSteps = 1;            // サブステップ。高いほどシミュレーションが安定する

		float horizontalBlend = 0.15f; // 簡易マント時の横方向の結合強度 (0.0f〜0.5f)

		ClothSimType simType = ClothSimType::kVerlet; // シミュレーション方式
	};

	// 布の質点
	struct ClothPoint {
		MyMath::Vector3 pos;      // 現在位置
		MyMath::Vector3 pre_pos;  // 前回の位置（Verlet用）/ 制約射影前の予測位置（PBD用）
		float weight;             // 重み（0.0なら固定点、1.0なら動く点）
		std::string anchorPartName = "";        // 空なら追従なし
		MyMath::Vector3 anchorLocalOffset = {}; // パーツローカル空間でのオフセット
		MyMath::Vector3 velocity = {};          // 明示的な速度（PBD用、Verletでは未使用）
	};

	// 2つの質点をつなぐバネ
	struct ClothConstraint {
		int p1_index;       // 繋ぐ質点1のインデックス
		int p2_index;       // 繋ぐ質点2のインデックス
		float rest_length;  // バネの自然長（基準となる距離）
		ConstraintType type; // バネの種類
	};

	// 布に当てる風（箱の中だけ効く）
	struct ClothWindField {
		bool isActive = false;
		MyMath::Vector3 direction = { 0.0f, 0.0f, 1.0f }; // 風の基本方向
		float baseStrength = 10.0f;                       // 基本的な風の強さ
		float gustiness = 5.0f;                           // 突風のゆらぎ幅（ノイズ）
		float frequency = 2.0f;                           // ゆらぎの速さ
		MyMath::AABB area = { {-10.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f} }; // 効果範囲
	};

	//=============================================================================
	// モデル
	//=============================================================================


	/// <summary>
	/// 3D空間の描画に使用するモデルクラス。
	/// 外部3Dモデルファイル（OBJ/gLTF）の読み込み、描画制御、マテリアル・ライトの設定をはじめ、
	/// スケルトン構造に基づいたアニメーション、Compute Shaderを使用したGPUスキニング（Compute Skinning）、
	/// さらにはVerlet法およびPBD（Position-Based Dynamics）を用いたクロスシミュレーション（布・マント）など、
	/// 多岐にわたる3Dグラフィックスオブジェクトの表現・演算の責務を持ちます。
	/// </summary>
	class Model {
	public:
		// --- 壊す・元のデータ ---
		~Model();

		/// <summary>読んだ元の頂点とインデックス（CPU 側。バインドポーズ）。エディタでクリックした物を当てるのに使う。無ければ nullptr</summary>
		const ModelData* GetModelData() const;

		// --- 型 ---
		/// <summary>描く頂点（GPU へ送る形）</summary>
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
			MyMath::Vector3 normal;
		};

		/// <summary>マテリアルの定数（GPU へ送る形。シェーダの並びと同じ）</summary>
		struct Material {
			MyMath::Vector4 color;
			int lightingMode; // (0=なし, 1=Lambert, 2=HalfLambert)
			float shininess;
			std::array<float, 2> padding0; // 16 バイト境界合わせ
			MyMath::Matrix4x4 uvTransform;
			float environmentCoefficient;
			std::array<float, 3> padding1; // 16 バイト境界合わせ
		};

		/// <summary>この体のサブメッシュ（範囲・テクスチャ・自分のマテリアル）</summary>
		struct SubMesh {
			uint32_t indexOffset = 0;
			uint32_t indexCount = 0;
			uint32_t textureHandle = 0;

			/// <summary>DCC側でのメッシュ名</summary>
			std::string name;

			/// <summary>
			/// 描画するか。false のサブメッシュは飛ばされます。
			/// </summary>
			/// <remarks>
			/// 射撃時だけライフル、格闘時だけサーベルを出す、といった持ち替えに使います。
			/// 武器をモデルに含めて手のボーンにスキニングしておけば、
			/// 表示を切り替えるだけで追従まで済みます。
			/// </remarks>
			bool visible = true;

			/// <summary>マテリアルの値（GPU へはフレームごとのリングに写す）。サブメッシュは vector の中を動くので、場所の動かないヒープに置く</summary>
			std::unique_ptr<FrameConstant<Material>> materialConstant;
			Material* materialData = nullptr;

			// サブメッシュ単位のUVパラメータ（materialData->uvTransformの再計算元）
			MyMath::Vector3 uvTranslate = { 0.0f, 0.0f, 0.0f };
			MyMath::Vector3 uvScale = { 1.0f, 1.0f, 1.0f };
			MyMath::Vector3 uvRotate = { 0.0f, 0.0f, 0.0f };
		};

		/// <summary>
		/// ライティングの計算方式を表す列挙型。
		/// </summary>
		enum class LightingMode : int32_t {
			kNone = 0,        // ライティングなし
			kLambert = 1,      // 通常のランバート反射
			kHalfLambert = 2,  // ハーフランバート反射
		};

		// --- 作る・初期化 ---
		/// <summary>
		/// OBJファイルから3Dモデルのインスタンスを生成します。
		/// </summary>
		/// <param name="modelName">モデル名（フォルダ名およびファイル名）</param>
		/// <returns>生成されたModelのユニークポインタ</returns>
		static std::unique_ptr<Model> CreateFromOBJ(const std::string& modelName);

		/// <summary>
		/// GLTFファイルから3Dモデルのインスタンスを生成します。
		/// </summary>
		/// <param name="modelName">モデル名（フォルダ名およびファイル名）</param>
		/// <returns>生成されたModelのユニークポインタ</returns>
		static std::unique_ptr<Model> CreateFromGLTF(const std::string& modelName);

		/// <summary>
		/// フォルダとファイル名を直接指定して読みます（OBJ/gLTF どちらも）。
		/// </summary>
		/// <remarks>
		/// `CreateFromOBJ` / `CreateFromGLTF` は作業ディレクトリ（＝ゲーム）の `resources/` を見ます。
		/// **エンジン自身の素材はこちらで `EngineAsset(...)` のフォルダを渡してください。**
		/// </remarks>
		static std::unique_ptr<Model> CreateFromFile(const std::string& directoryPath, const std::string& filename);

		/// <summary>
		/// モデルファイル（OBJ/gLTF）からデータを読み込み、各種バッファリソースや骨組み等の初期化を行います。
		/// </summary>
		/// <param name="directoryPath">モデルファイルが格納されているディレクトリパス</param>
		/// <param name="filename">モデルのファイル名</param>
		void Initialize(const std::string& directoryPath, const std::string& filename);

		/// <summary>
		/// 簡易的な球体モデルのインスタンスを生成します。
		/// </summary>
		/// <param name="textureHandle">球体に適用するテクスチャのハンドル（0の場合は白テクスチャ）</param>
		/// <returns>生成された球体Modelのユニークポインタ</returns>
		static std::unique_ptr<Model> CreateSphere(uint32_t textureHandle = 0);

		/// <summary>
		/// 簡易的な球体モデルの頂点・インデックス・マテリアルリソースを初期化します。
		/// </summary>
		/// <param name="textureHandle">球体に適用するテクスチャのハンドル</param>
		void InitializeSphere(uint32_t textureHandle);

		/// <summary>
		/// クロスシミュレーション（布物理）モデルのインスタンスを生成します。
		/// </summary>
		/// <param name="size">布の全体サイズ（幅、高さ）</param>
		/// <param name="div">グリッドの分割数</param>
		/// <param name="textureHandle">布に適用するテクスチャのハンドル（0の場合は白テクスチャ）</param>
		/// <returns>生成された布Modelのユニークポインタ</returns>
		static std::unique_ptr<Model> CreateCloth(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle = 0);

		/// <summary>
		/// クロスシミュレーション（布物理）用の各種質点、制約、バッファリソースを初期化します。
		/// </summary>
		/// <param name="size">布の全体サイズ（幅、高さ）</param>
		/// <param name="div">グリッドの分割数</param>
		/// <param name="textureHandle">布に適用するテクスチャのハンドル</param>
		void InitializeCloth(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle);

		/// <summary>
		/// 縦方向の制約のみを維持する簡易マントモデルのインスタンスを生成します。
		/// </summary>
		/// <param name="size">マントの全体サイズ（幅、高さ）</param>
		/// <param name="div">グリッドの分割数</param>
		/// <param name="textureHandle">マントに適用するテクスチャのハンドル（0の場合は白テクスチャ）</param>
		/// <returns>生成された簡易マントModelのユニークポインタ</returns>
		static std::unique_ptr<Model> CreateSimpleCape(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle = 0);

		/// <summary>
		/// 簡易マントモデル用の各種質点（一番上の行を固定）、縦方向のバネ制約、バッファリソースを初期化します。
		/// </summary>
		/// <param name="size">マントの全体サイズ（幅、高さ）</param>
		/// <param name="div">グリッドの分割数</param>
		/// <param name="textureHandle">マントに適用するテクスチャのハンドル</param>
		void InitializeSimpleCape(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle);

		// --- 更新 ---
		/// <summary>
		/// 設定されたシミュレーション方式（Verlet / PBD）に応じてクロスシミュレーションを更新し、頂点バッファを書き換えます。
		/// </summary>
		/// <param name="dt">デルタタイム（経過時間）</param>
		/// <param name="gravity">適用する重力加速度</param>
		/// <param name="windField">風の効果範囲およびパラメータ（省略時はnullptr）</param>
		/// <param name="collisionResolver">衝突判定と座標解決を行う外部関数（省略時はnullptr）</param>
		void UpdateCloth(float dt, const MyMath::Vector3& gravity, const ClothWindField* windField = nullptr, const std::function<void(MyMath::Vector3&)>& collisionResolver = nullptr);

		/// <summary>
		/// アニメーションや階層ノード構造、骨組み（Skeleton）、スキニングクラスター（SkinCluster）の行列更新を行います。
		/// スキニング有効時はCompute Shaderを用いた頂点計算（DispatchSkinning）も内部で実行します。
		/// </summary>
		/// <param name="worldTransform">モデルの配置情報を管理するワールド変換クラス</param>
		/// <param name="camera">描画に使用するカメラクラス</param>
		void Update(WorldTransform& worldTransform, const Camera& camera);

		/// <summary>
		/// アニメーションの時間を1フレームぶん進めて、骨の姿勢を作ります（GPU は触らない）。
		/// **ロジックの更新1回につき1回**呼んでください（描画ごとに呼ぶと、描画の回数で速さが変わる）
		/// </summary>
		void AdvanceAnimation() { AdvanceAnimation(kFixedDeltaTime); }
		/// <summary>`seconds` 秒ぶん進める（ECS は World のゲームの時間で。スロー・ヒットストップが効く）</summary>
		void AdvanceAnimation(float seconds);

		/// <summary>
		/// 描く直前の準備。骨の行列をまとめ、スキニングならコンピュートシェーダで頂点を変形し、行列を GPU へ送ります。
		/// worldTransform.matWorld_ に置いた行列が基準になります。**コンピュートは PSO を差し替えるので、描き始める前にまとめて呼ぶこと**
		/// </summary>
		void PrepareDraw(WorldTransform& worldTransform);

		/// <summary>骨（スキニング）を持っているか</summary>
		bool HasSkeleton() const { return hasSkeleton_; }

		// --- 描画 ---
		/// <summary>
		/// 3Dオブジェクト描画前の共通パイプライン設定（ルートシグネチャ、パイプラインステート、トポロジの設定）を行います。
		/// </summary>
		/// <param name="blendMode">適用するブレンドモード（デフォルトはkNormal）</param>
		static void PreDraw(BlendMode blendMode = BlendMode::kNormal);

		/// <summary>
		/// 3Dオブジェクト描画後の処理を行います（現在は空の実装）。
		/// </summary>
		static void PostDraw();

		/// <summary>
		/// 標準のテクスチャハンドルを使用して、3Dモデルを画面に描画します。
		/// </summary>
		/// <param name="worldTransform">ワールド変換データ</param>
		/// <param name="camera">表示用のカメラ</param>
		/// <param name="objectColor">適用するカラーオブジェクト（省略時はデフォルトカラーを使用）</param>
		void Draw(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor = nullptr);

		/// <summary>
		/// 外部から明示的にテクスチャハンドルを指定して、3Dモデルを画面に描画します。
		/// </summary>
		/// <param name="worldTransform">ワールド変換データ</param>
		/// <param name="camera">表示用のカメラ</param>
		/// <param name="textureHandle">差し替えるテクスチャのハンドル</param>
		/// <param name="objectColor">適用するカラーオブジェクト（省略時はデフォルトカラーを使用）</param>
		void Draw(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor = nullptr);

		/// <summary>このモデルが使うパイプライン（布かどうかで変わる）。描画キューのソートキーに使います</summary>
		PipelineType GetPipelineType() const;

		/// <summary>ルートシグネチャと PSO だけを設定します。`Draw` はこれと `DrawBound` を続けて呼ぶだけ</summary>
		void BindPipeline() const;

		/// <summary>
		/// パイプラインを設定せずに描きます。**同じパイプラインのモデルを続けて描くとき**、描画キューが
		/// `BindPipeline` を変わり目だけで呼び、残りはこちらで描きます（設定し直しの無駄を省く）
		/// </summary>
		void DrawBound(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor = nullptr);
		/// <summary>DrawBound のテクスチャを差し替える版</summary>
		void DrawBound(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor = nullptr);

		/// <summary>形とテクスチャの共有リソース（同じファイルのモデルは同じものを指す）。描画キューで同じものをまとめるのに使います</summary>
		const void* GetSharedResourceKey() const { return resource_.get(); }

		/// <summary>レイトレの当たりの形（BLAS を作る材料）。頂点の先頭 12 バイトが位置（float3）</summary>
		struct RayGeometry {
			/// <summary>頂点のバッファ。形が変わらないモデルでは、同じ形を共有する鍵にもなる</summary>
			ID3D12Resource* vertexBuffer = nullptr;
			D3D12_GPU_VIRTUAL_ADDRESS vertices = 0;
			UINT vertexCount = 0;
			UINT vertexStride = 0;
			/// <summary>インデックス。無ければ 0（頂点を3つずつ三角形にする）</summary>
			ID3D12Resource* indexBuffer = nullptr;
			D3D12_GPU_VIRTUAL_ADDRESS indices = 0;
			UINT indexCount = 0;
			DXGI_FORMAT indexFormat = DXGI_FORMAT_R32_UINT;
			/// <summary>スキニングで毎フレーム形が変わる（このモデル専用の BLAS を毎フレーム作り直す）</summary>
			bool dynamic = false;
		};
		/// <summary>レイトレの当たりの形。布（CPU で形を作り、描く直前に写す）は今は持たないので false</summary>
		bool GetRayGeometry(RayGeometry& out) const;

		/// <summary>
		/// ECS の PBR の描画が、このモデルから形と材質だけを借りるための1区切り（サブメッシュ）。
		/// </summary>
		/// <remarks>
		/// ECS は Model の描く関数（DrawBound）を使わず、パイプラインと定数を RenderSystem が自分で設定する。
		/// Model から借りるのは「頂点・インデックス・どこからどこまで・どのテクスチャ」だけ。
		/// </remarks>
		struct PbrSubMesh {
			/// <summary>インデックスで描くか。false なら頂点を先頭から vertexCount 個</summary>
			bool indexed = true;
			uint32_t indexOffset = 0;
			uint32_t count = 0;
			uint32_t baseColorTexture = 0;
			/// <summary>ファイルに書いてあった PBR の値。共有部の無いモデル（自分で頂点を作った物）は nullptr</summary>
			const PbrMaterialData* pbr = nullptr;
			/// <summary>無ければ UINT32_MAX</summary>
			uint32_t metallicRoughnessTexture = UINT32_MAX;
			uint32_t normalTexture = UINT32_MAX;
			uint32_t emissiveTexture = UINT32_MAX;
			uint32_t occlusionTexture = UINT32_MAX;
		};
		/// <summary>描く頂点（スキニングなら変形した後）とインデックスを設定する。布は今は描けないので false</summary>
		bool BindGeometry(ID3D12GraphicsCommandList* commandList) const;
		/// <summary>見えているサブメッシュごとに呼ぶ。サブメッシュの無いモデルは全体を1つとして</summary>
		void ForEachVisibleSubMesh(const std::function<void(const PbrSubMesh&)>& function) const;

		/// <summary>
		/// このフレームの TLAS（RenderSystem が作る）。0 以外の間、普通の3Dモデルは影の付く "Object3dRT" で描きます。
		/// 描き終わったら 0 に戻してください（他の描き手が古い TLAS を引かないように）
		/// </summary>
		static void SetRaytracingScene(D3D12_GPU_VIRTUAL_ADDRESS tlas) { raytracingScene_ = tlas; }
		/// <summary>このフレームの TLAS（無ければ 0）</summary>
		static D3D12_GPU_VIRTUAL_ADDRESS GetRaytracingScene() { return raytracingScene_; }

		// --- 光 ---
		/// <summary>
		/// 全てのインスタンスに共通で適用されるデフォルトの平行光源を設定します。
		/// </summary>
		/// <param name="light">デフォルトにする平行光源へのポインタ</param>
		static void SetDefaultDirectionalLight(DirectionalLight* light) { defaultDirectionalLight_ = light; }

		/// <summary>
		/// このインスタンス固有の平行光源を設定します。
		/// </summary>
		/// <param name="light">使用する平行光源へのポインタ</param>
		void SetDirectionalLight(DirectionalLight* light) { directionalLight_ = light; }

		/// <summary>
		/// 全てのインスタンスに共通で適用されるデフォルトの点光源を設定します。
		/// </summary>
		/// <param name="light">デフォルトにする点光源へのポインタ</param>
		static void SetDefaultPointLight(PointLight* light) { defaultPointLight_ = light; }

		/// <summary>
		/// このインスタンス固有の点光源を設定します。
		/// </summary>
		/// <param name="light">使用する点光源へのポインタ</param>
		void SetPointLight(PointLight* light) { pointLight_ = light; }

		/// <summary>
		/// 全てのインスタンスに共通で適用されるデフォルトのスポットライトを設定します。
		/// </summary>
		/// <param name="light">デフォルトにするスポットライトへのポインタ</param>
		static void SetDefaultSpotLight(SpotLight* light) { defaultSpotLight_ = light; }

		/// <summary>
		/// このインスタンス固有のスポットライトを設定します。
		/// </summary>
		/// <param name="light">使用するスポットライトへのポインタ</param>
		void SetSpotLight(SpotLight* light) { spotLight_ = light; }

		// --- 材質（色・光の当たり方・ブレンド・UV・映り込み） ---
		/// <summary>
		/// デフォルトのオブジェクトカラーを設定します。
		/// </summary>
		/// <param name="color">適用するRGBAカラーベクトル</param>
		void SetColor(const MyMath::Vector4& color);

		/// <summary>
		/// マテリアルの輝き具合（鏡面反射の強さ）を設定します。
		/// </summary>
		/// <param name="shininess">輝度（乗算値）</param>
		void SetShininess(float shininess);

		/// <summary>
		/// マテリアルの輝き具合（鏡面反射の強さ）を取得します。
		/// </summary>
		/// <returns>輝度（設定されていない場合は0.0f）</returns>
		float GetShininess() const { return materialData ? materialData->shininess : 0.0f; }

		/// <summary>
		/// ライティングの種類を設定します
		/// </summary>
		/// <param name="mode">ライティングモード</param>
		void SetLightingMode(LightingMode mode);

		/// <summary>
		/// ライティングの種類を取得します
		/// </summary>
		/// <returns>ライティングモード</returns>
		LightingMode GetLightingMode() const { return materialData ? static_cast<LightingMode>(materialData->lightingMode) : LightingMode::kNone; }

		/// <summary>
		/// このモデルを描くときのブレンドモードを設定します。
		/// </summary>
		/// <param name="blendMode">合成方法（既定は kNormal）</param>
		/// <remarks>
		/// **`PreDraw(BlendMode)` の引数はここには届きません。**
		/// `Draw` が描画のたびにパイプラインを張り直すので、PreDraw で選んだブレンドは
		/// 毎回上書きされます。加算で乗せたいモデル（フィールド制限のリングなど）は
		/// こちらを使ってください。
		/// </remarks>
		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

		/// <summary>現在のブレンドモードを取得します</summary>
		BlendMode GetBlendMode() const { return blendMode_; }

		/// <summary>
		/// UVTransformを設定します
		/// </summary>
		/// <param name="translate">適応するUV座標</param>
		void SetUVTranslate(const MyMath::Vector3& translate) { uvTranslate_ = translate; UpdateUVTransform(); }

		/// <summary>
		/// UVTransformを取得します
		/// </summary>
		/// <returns>適応するUV座標</returns>
		const MyMath::Vector3& GetUVTranslate() const { return uvTranslate_; }

		/// <summary>
		/// UVScaleを設定します
		/// </summary>
		/// <param name="scale">適応するUVScale</param>
		void SetUVScale(const MyMath::Vector3& scale) { uvScale_ = scale; UpdateUVTransform(); }

		/// <summary>
		/// UVScaleを取得します
		/// </summary>
		/// <returns>UVScale</returns>
		const MyMath::Vector3& GetUVScale() const { return uvScale_; }

		/// <summary>
		/// UVRotateを設定します
		/// </summary>
		/// <param name="rotate">UVRotate</param>
		void SetUVRotate(const MyMath::Vector3& rotate) { uvRotate_ = rotate; UpdateUVTransform(); }

		/// <summary>
		/// UVRotateを取得します
		/// </summary>
		/// <returns>UVRotate</returns>
		const MyMath::Vector3& GetUVRotate() const { return uvRotate_; }

		/// <summary>
		/// 環境マップ（鏡面反射等）に使用するテクスチャハンドルを設定します。
		/// </summary>
		/// <param name="textureHandle">環境マップのテクスチャハンドル</param>
		void SetEnvironmentTexture(uint32_t textureHandle) { environmentTextureHandle_ = textureHandle; }

		/// <summary>
		/// 環境マップの適用割合（影響度係数）を設定します。
		/// </summary>
		/// <param name="coefficient">環境マップ係数（0.0fで無効、1.0fで最大）</param>
		void SetEnvironmentCoefficient(float coefficient);

		// --- サブメッシュ ---
		// サブメッシュ数（1以下ならマルチメッシュではない従来モデル）
		size_t GetSubMeshCount() const { return subMeshes_.size(); }

		// サブメッシュ単位でのプロパティ変更
		/// <summary>サブメッシュ名を取得します。範囲外なら空文字。</summary>
		const std::string& GetSubMeshName(size_t index) const;

		/// <summary>
		/// 名前からサブメッシュの添字を引きます。見つからなければ -1。
		/// </summary>
		/// <remarks>
		/// 添字は書き出し順に依存して壊れやすいので、武器の出し分けなど
		/// 意味のある切り替えは名前で引いてください。
		/// </remarks>
		int FindSubMeshIndex(const std::string& name) const;

		/// <summary>サブメッシュの表示を切り替えます。</summary>
		void SetSubMeshVisible(size_t index, bool visible);

		/// <summary>サブメッシュが表示されているか。範囲外なら false。</summary>
		bool IsSubMeshVisible(size_t index) const;

		/// <summary>
		/// 名前でサブメッシュの表示を切り替えます。
		/// </summary>
		/// <returns>そのサブメッシュが見つかったか</returns>
		bool SetSubMeshVisible(const std::string& name, bool visible);

		/// <summary>全サブメッシュの表示を戻します。</summary>
		void ShowAllSubMeshes();

		void SetSubMeshTexture(size_t index, uint32_t textureHandle);
		void SetSubMeshShininess(size_t index, float shininess);
		void SetSubMeshLightingMode(size_t index, LightingMode mode);
		void SetSubMeshColor(size_t index, const MyMath::Vector4& color);

		LightingMode GetSubMeshLightingMode(size_t index) const {
			return (index < subMeshes_.size() && subMeshes_[index].materialData)
				? static_cast<LightingMode>(subMeshes_[index].materialData->lightingMode)
				: LightingMode::kNone;
		}

		// サブメッシュ単位のUV設定
		void SetSubMeshUVTranslate(size_t index, const MyMath::Vector3& translate);
		void SetSubMeshUVScale(size_t index, const MyMath::Vector3& scale);
		void SetSubMeshUVRotate(size_t index, const MyMath::Vector3& rotate);

		MyMath::Vector3 GetSubMeshUVTranslate(size_t index) const {
			return index < subMeshes_.size() ? subMeshes_[index].uvTranslate : MyMath::Vector3{ 0.0f, 0.0f, 0.0f };
		}
		MyMath::Vector3 GetSubMeshUVScale(size_t index) const {
			return index < subMeshes_.size() ? subMeshes_[index].uvScale : MyMath::Vector3{ 1.0f, 1.0f, 1.0f };
		}
		MyMath::Vector3 GetSubMeshUVRotate(size_t index) const {
			return index < subMeshes_.size() ? subMeshes_[index].uvRotate : MyMath::Vector3{ 0.0f, 0.0f, 0.0f };
		}

		// --- 色 ---
		/// <summary>
		/// マテリアルのベースカラー（RGBA）を取得します。
		/// </summary>
		/// <returns>カラーベクトルへの参照</returns>
		const MyMath::Vector4& GetColor() const { return materialData->color; }

		// --- 布 ---
		/// <summary>
		/// クロスシミュレーションの物理パラメータ構造体を取得します。
		/// </summary>
		/// <returns>物理パラメータ構造体への参照</returns>
		ClothParameters& GetClothParams() { return clothParams_; }

		/// <summary>
		/// クロスシミュレーションを構成する全質点（点）の配列を取得します。
		/// </summary>
		/// <returns>質点ベクターへの参照</returns>
		std::vector<ClothPoint>& GetClothPoints() { return clothPoints_; }

		/// <summary>
		/// 布の分割数を取得します。
		/// </summary>
		/// <returns>分割数</returns>
		uint32_t GetClothDiv() const { return clothDiv_; }

		// --- 終了・片付け ---
		/// <summary>
		/// システム終了時にダミー光源などの静的リソースを解放します。
		/// </summary>
		static void Finalize();

		/// <summary>
		/// ゲームが読んだモデル・アニメーションのキャッシュと、ゲームが渡した既定のライトを手放します。
		/// </summary>
		/// <remarks>ゲームの Model が全部消えた後（ゲームを片付けた後）に呼んでください。</remarks>
		static void ClearGameCaches();

		// --- 布のデバッグ表示 ---
		/// <summary>
		/// クロスシミュレーションの構造体をワイヤーフレーム（線画）として描画します。
		/// </summary>
		/// <param name="worldTransform">適用するワールド変換データ</param>
		/// <param name="drawStructural">構成バネ（白）を描画するかどうか</param>
		/// <param name="drawShear">せん断バネ（黄）を描画するかどうか</param>
		/// <param name="drawBending">曲げバネ（水色）を描画するかどうか</param>
		void DrawWireframe(const WorldTransform& worldTransform, bool drawStructural = true, bool drawShear = false, bool drawBending = false);

		// --- アニメーション ---
		/// <summary>アニメーションの再生方法</summary>
		enum class AnimationPlayback {
			/// <summary>末尾まで来たら頭へ戻る（歩行・待機など）</summary>
			Loop,
			/// <summary>末尾で止まり、最後の姿勢を保持する（着地硬直・起き上がり・射撃など）</summary>
			Once,
		};

		/// <summary>
		/// アニメーションを再生します。
		/// </summary>
		/// <param name="directoryPath">アニメーションファイルのあるディレクトリパス</param>
		/// <param name="filename">アニメーションファイル名</param>
		/// <param name="clipName">ファイル内のクリップ名。空ならファイル内の最初のクリップ</param>
		/// <param name="playback">ループさせるか、1回で止めるか</param>
		/// <remarks>
		/// 既に同じクリップを同じ再生方法で流している場合は何もしません。
		/// そのため「状態を見て毎フレーム呼ぶ」使い方をしても、先頭で止まり続けたりしません。
		/// 状態→クリップの対応表はこの前提で書いてください。
		/// fadeSeconds が 0 より大きければ、切り替えた瞬間の姿勢からその秒で新しいクリップへ混ぜます。
		/// </remarks>
		void PlayAnimation(const std::string& directoryPath, const std::string& filename,
			const std::string& clipName = "",
			AnimationPlayback playback = AnimationPlayback::Loop,
			float fadeSeconds = 0.0f);

		/// <summary>
		/// クリップの決まった時間の姿勢にします（時間は進めない。エディタで止めたまま姿勢を見る）。上半身レイヤーと混ぜ途中は消えます。
		/// </summary>
		void PreviewAnimation(const std::string& directoryPath, const std::string& filename, const std::string& clipName, float seconds);

		/// <summary>
		/// 同じクリップを頭から再生し直します。
		/// </summary>
		/// <remarks>
		/// 同じ技を続けて出したときなど、明示的に巻き戻したい場合に使います。
		/// </remarks>
		void RestartAnimation(float fadeSeconds = 0.0f);

		/// <summary>今のクリップの再生位置（秒）。見た目のためだけに使う（ゲームの挙動の根拠にしない）</summary>
		float GetAnimationTime() const { return animationTime_; }
		/// <summary>今のクリップの長さ（秒）。流していなければ 0</summary>
		float GetAnimationDuration() const { return animation_ ? animation_->duration : 0.0f; }
		/// <summary>新しいクリップへ混ぜている途中か</summary>
		bool IsAnimationFading() const { return fadeDuration_ > 0.0f; }
		/// <summary>上半身レイヤーの再生位置（秒）と長さ。流していなければ 0</summary>
		float GetLayerTime() const { return upperLayer_.time; }
		/// <summary>上半身レイヤーを流しているか（止めている途中は false）</summary>
		bool IsLayerActive() const { return upperLayer_.animation != nullptr && !upperLayer_.stopping; }
		/// <summary>骨の名前の一覧（親が先）</summary>
		std::vector<std::string> GetJointNames() const;

		/// <summary>
		/// 全身のクリップの再生速度。1 で等速、2 で倍速、0 で止まる。既定は 1。
		/// </summary>
		/// <remarks>
		/// PlayAnimation でクリップを替えても戻りません（替えた先にも効き続ける）。
		/// クリップごとに速さを変えたいときは、PlayAnimation の前後で毎回入れてください。
		/// </remarks>
		void SetAnimationSpeed(float speed) { animationSpeed_ = speed; }
		/// <summary>全身のクリップの再生速度</summary>
		float GetAnimationSpeed() const { return animationSpeed_; }

		/// <summary>重ねているレイヤーの再生速度。考え方は SetAnimationSpeed と同じ。既定は 1</summary>
		void SetAnimationLayerSpeed(float speed) { layerAnimationSpeed_ = speed; }

		// --- 関節（足す回転・行列） ---
		/// <summary>
		/// ボーンにアニメーションの上から追加の回転を掛けます（上半身の追従など）。
		/// </summary>
		/// <param name="jointName">ボーン名。モデルが持っていない名前は無視されます</param>
		/// <param name="rotation">親空間で掛ける回転</param>
		/// <remarks>
		/// クリップを流し込んだ直後に適用されるので、毎フレーム呼んでも回転は累積しません。
		/// 逆に「一度呼んだら解除するまで効き続ける」ので、不要になったら
		/// 単位クォータニオンを渡すか ClearJointAdditiveRotations を呼んでください。
		///
		/// これは見た目だけの機能です。当たり判定や弾の発射方向は機体の向き
		/// （Locomotion の facingYaw）のままなので、ここで回した角度を
		/// ロジック側の判断に混ぜないでください。
		///
		/// アニメーションを再生していないモデルでは適用されません
		/// （毎フレーム上書きされる前提の実装のため）。
		/// </remarks>
		void SetJointAdditiveRotation(const std::string& jointName, const MyMath::Quaternion& rotation);

		/// <summary>追加回転を全て解除します。</summary>
		void ClearJointAdditiveRotations();

		/// <summary>
		/// ボーンの姿勢を取り出します（スケルトン空間）。
		/// </summary>
		/// <param name="jointName">ボーン名</param>
		/// <param name="out">見つかった場合に書き込まれる行列</param>
		/// <returns>そのボーンを持っていれば true</returns>
		/// <remarks>
		/// 銃口の位置のように「モーションに追従させたい点」を作るために使います。
		/// 返るのはモデルのローカル空間（スケルトン空間）なので、ワールドに置くには
		/// 呼ぶ側で WorldTransform の行列を掛けてください。
		///
		/// Update の後に呼んでください。値はその時点で計算済みのポーズのものです。
		/// </remarks>
		bool TryGetJointMatrix(const std::string& jointName, MyMath::Matrix4x4& out) const;

		// --- 上半身などのレイヤー ---
		/// <summary>
		/// 指定したボーン以下の部分木にだけ、別のクリップを重ねて流します。
		/// </summary>
		/// <param name="directoryPath">アニメーションファイルのあるディレクトリパス</param>
		/// <param name="filename">アニメーションファイル名</param>
		/// <param name="clipName">ファイル内のクリップ名</param>
		/// <param name="rootJointName">部分木の起点。上半身なら胸のボーン（このモデルでは "body"）</param>
		/// <param name="playback">ループさせるか、1回で止めるか</param>
		/// <remarks>
		/// 「下半身は走り、上半身は射撃」を作るための仕組みです。
		/// 全身のクリップを流した後にこのレイヤーが上書きされ、その後に
		/// SetJointAdditiveRotation の追加回転が乗ります。
		///
		/// PlayAnimation と同じく、同じ要求を毎フレーム出しても再生し直しません。
		/// 重みを持たないので、境目のボーンは1フレームで切り替わります。
		/// 止めるときは StopAnimationLayer を呼んでください。放っておくと流れ続けます。
		/// </remarks>
		void PlayAnimationOnLayer(const std::string& directoryPath, const std::string& filename,
			const std::string& clipName, const std::string& rootJointName,
			AnimationPlayback playback = AnimationPlayback::Once,
			float fadeSeconds = 0.0f);

		/// <summary>上半身レイヤーのクリップを頭からやり直します</summary>
		void RestartAnimationLayer(float fadeSeconds = 0.0f);

		/// <summary>重ねているレイヤーを止めます。全身が下のクリップだけになります。</summary>
		void StopAnimationLayer(float fadeSeconds = 0.0f);

		/// <summary>レイヤーの Once 再生が末尾に到達したか。流していなければ false。</summary>
		bool IsLayerAnimationFinished() const { return upperLayer_.finished; }

		/// <summary>
		/// Once 再生が末尾に到達したか。Loop 再生では常に false を返します。
		/// </summary>
		bool IsAnimationFinished() const { return isAnimationFinished_; }

		// --- デバッグ表示 ---
		/// <summary>
		/// デバッグ用にスケルトンの骨組み（ジョイント球、ボーン接続線）を3D空間に描画します。
		/// </summary>
		/// <param name="worldTransform">適用するワールド変換データ</param>
		void DrawSkeleton(const WorldTransform& worldTransform) const;

	private:
		// --- 形と GPU の物 ---
		/// <summary>
		/// ファイルから読み込んだモデルの共有部（頂点・インデックス・ウェイト・テクスチャ）。
		/// </summary>
		/// <remarks>
		/// 同じファイルから作った Model 同士でこれを共有します。球や布のように
		/// 自前で頂点を生成するモデルでは nullptr のままで、その場合は下の
		/// vertexResource / indexResource_ を自分で確保して使います。
		/// </remarks>
		std::shared_ptr<ModelResource> resource_;

		// リソース関連。ファイル読み込み時は resource_ 側が実体を持ち、ここにはビューだけが入ります
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
		/// <summary>布の頂点（CPU 側）。描く直前にそのフレームのリングへ写す</summary>
		std::vector<VertexData> clothVertices_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView{};

		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};
		UINT indexCount_ = 0;

		/// <summary>マテリアルの値（GPU へはフレームごとのリングに写す）。materialData はここを指す</summary>
		FrameConstant<Material> materialConstant;
		Material* materialData = nullptr;

		UINT vertexCount = 0;
		uint32_t textureHandle_ = 0;

		// --- 読み込み ---
		/// <summary>
		/// Assimpライブラリを使用して外部3Dモデルファイルをパースし、各種頂点・ボーンデータを抽出します。
		/// </summary>
		/// <param name="directoryPath">ファイルのあるディレクトリパス</param>
		/// <param name="filename">ファイル名</param>
		/// <returns>キャッシュ内のModelDataへの参照（アプリ終了まで生存します）</returns>
		/// <remarks>
		/// 同じファイルは一度しかパースしません。返り値を値で受けると頂点配列を
		/// まるごとコピーすることになるので、必ず const 参照で受けてください。
		/// </remarks>
		const ModelData& LoadModelFile(const std::string& directoryPath, const std::string& filename);

		/// <summary>
		/// Wavefront .mtl テンプレートファイルからテクスチャパスやUVスケールなどの情報を読み込みます。
		/// </summary>
		/// <param name="directoryPath">ファイルのあるディレクトリパス</param>
		/// <param name="filename">マテリアルファイル名</param>
		/// <returns>読み込まれたMaterialData構造体</returns>
		MaterialData LoadMaterialTemplateFile(const std::string& directoryPath, const std::string& filename);

		// --- 光・色 ---
		static DirectionalLight* defaultDirectionalLight_;
		DirectionalLight* directionalLight_ = nullptr;

		static PointLight* defaultPointLight_;
		PointLight* pointLight_ = nullptr;

		static inline D3D12_GPU_VIRTUAL_ADDRESS raytracingScene_ = 0;
		static std::unique_ptr<PointLight> dummyPointLight_;

		std::unique_ptr<ObjectColor> defaultObjectColor_;

		static SpotLight* defaultSpotLight_;
		SpotLight* spotLight_ = nullptr;

		static std::unique_ptr<SpotLight> dummySpotLight_;

		// --- UV とサブメッシュ ---
		MyMath::Vector3 uvTranslate_ = { 0.0f, 0.0f, 0.0f };
		MyMath::Vector3 uvScale_ = { 1.0f, 1.0f, 1.0f };
		MyMath::Vector3 uvRotate_ = { 0.0f, 0.0f, 0.0f };

		// uvTranslate_/uvScale_/uvRotate_ から materialData->uvTransform を再計算する
		void UpdateUVTransform();

		// サブメッシュのuvTranslate/uvScale/uvRotate から subMeshes_[index].materialData->uvTransform を再計算する
		void UpdateSubMeshUVTransform(size_t index);

		std::vector<SubMesh> subMeshes_;

		// --- 布 ---
		std::vector<ClothPoint> clothPoints_;             // 質点の配列
		std::vector<ClothConstraint> clothConstraints_;   // バネ制約の配列
		uint32_t clothDiv_ = 0;                           // 分割数
		bool isSimpleCape_ = false;                       // 【追加】簡易マントモードかどうかのフラグ

		ClothParameters clothParams_;

		// 風のゆらぎ計算用のタイマー
		float clothTotalTime_ = 0.0f;

		/// <summary>
		/// Position-Based Dynamics (PBD) スキームを用いたクロスシミュレーション更新処理です。
		/// 位置制約射影から明示的な速度の再計算、横ブレンド処理などを行い、頂点を更新します。
		/// </summary>
		/// <param name="dt">デルタタイム（経過時間）</param>
		/// <param name="gravity">適用する重力加速度</param>
		/// <param name="windField">風の効果範囲およびパラメータ</param>
		/// <param name="collisionResolver">衝突解決用のコールバック関数</param>
		void UpdateClothPBD(float dt, const MyMath::Vector3& gravity, const ClothWindField* windField, const std::function<void(MyMath::Vector3&)>& collisionResolver);

		// --- ノードとアニメーション ---
		Node rootNode_;

		/// <summary>
		/// Assimpのノード構造をエンジン独自のNode構造体に再帰的に読み替え、SRTの右手系から左手系への変換を行います。
		/// </summary>
		/// <param name="node">Assimpの入力ノード構造体</param>
		/// <returns>変換後のNode構造体</returns>
		Node ReadNode(aiNode* node);

		/// <summary>
		/// 階層ノード木構造を再帰的に巡回し、各ノードのアニメーション補間および親行列との合成を行ってworldMatrixを算出します。
		/// </summary>
		/// <param name="node">計算対象の現在のノード</param>
		/// <param name="parentMatrix">親ノードの合成ワールド行列</param>
		void UpdateNodeRecursive(Node& node, const MyMath::Matrix4x4& parentMatrix);

		/// <summary>
		/// 再生中のアニメーション。キー列は共有キャッシュの実体なので、ここは参照だけ持ちます。
		/// </summary>
		const Animation* animation_ = nullptr;

		float animationTime_ = 0.0f;
		bool hasAnimation_ = false;
		/// <summary>再生速度（全身・レイヤー）。1 で等速</summary>
		float animationSpeed_ = 1.0f;
		float layerAnimationSpeed_ = 1.0f;

		/// <summary>今流しているクリップの識別子（パス+クリップ名）。二重再生の抑止に使う</summary>
		std::string currentClipKey_;

		AnimationPlayback playback_ = AnimationPlayback::Loop;

		/// <summary>Once 再生が末尾に達したか</summary>
		bool isAnimationFinished_ = false;

		/// <summary>この機体だけの現在ポーズ。共有すると全員が同じ動きになります</summary>
		Skeleton skeleton_;

		/// <summary>アニメーションの上から掛ける、ボーンごとの追加回転</summary>
		std::map<std::string, MyMath::Quaternion> jointAdditiveRotations_;

		/// <summary>
		/// 部分木にだけ重ねて流すクリップ（上半身の射撃など）。
		/// </summary>
		/// <remarks>
		/// 下のクリップとは尺も再生方法も違うので、再生時刻を別に持ちます。
		/// animation が nullptr なら何も重ねません。
		/// </remarks>
		struct AnimationLayer {
			const Animation* animation = nullptr;
			std::string clipKey;
			std::string rootJoint;
			float time = 0.0f;
			AnimationPlayback playback = AnimationPlayback::Once;
			bool finished = false;
			/// <summary>混ぜる元の姿勢（全部の骨）と経過。duration が 0 なら混ぜていない</summary>
			std::vector<MyMath::QuaternionTransform> fadeFrom;
			float fadeElapsed = 0.0f;
			float fadeDuration = 0.0f;
			/// <summary>止めている途中（下のクリップの姿勢へ戻している）</summary>
			bool stopping = false;
		};
		AnimationLayer upperLayer_;

		/// <summary>今の骨の姿勢を写す（混ぜる元）</summary>
		std::vector<MyMath::QuaternionTransform> CapturePose() const;
		/// <summary>切り替えた瞬間の姿勢。fadeDuration_ が 0 なら混ぜていない</summary>
		std::vector<MyMath::QuaternionTransform> fadeFrom_;
		float fadeElapsed_ = 0.0f;
		float fadeDuration_ = 0.0f;
		bool hasSkeleton_ = false;

		// --- スキニング ---
		/// <summary>
		/// パレットのみこの機体専用。ウェイト（influence）と逆バインド行列は resource_ から借ります。
		/// </summary>
		SkinCluster skinCluster_;

		/// <summary>
		/// この機体専用のパレットバッファとそのSRVを作り、共有部を resource_ から借りた SkinCluster を返します。
		/// </summary>
		SkinCluster CreateInstanceSkinCluster();

		// --- 描き方 ---
		uint32_t environmentTextureHandle_ = 0;
		/// <summary>このモデルの合成方法。既定は不透明と同じ kNormal</summary>
		BlendMode blendMode_ = BlendMode::kNormal;

		// --- スキニング（コンピュート） ---
		GpuResource outputVerticesResource_;
		D3D12_VERTEX_BUFFER_VIEW outputVertexBufferView_{};
		uint32_t outputUavIndex_ = 0;

		struct SkinningInformation { uint32_t numVertices; };
		Microsoft::WRL::ComPtr<ID3D12Resource> skinningInfoResource_;
		SkinningInformation* skinningInfoData_ = nullptr;

		/// <summary>
		/// Compute Shaderを使用したGPUスキニングに必要な各種SRV、UAV（出力バッファ）、定数バッファ等の初期設定を行います。
		/// </summary>
		void InitializeComputeSkinning();

		/// <summary>レイヤーの時間を進め、部分木へ適用します（ApplyAnimation の直後）。</summary>
		void UpdateAnimationLayer(float seconds);

		/// <summary>jointAdditiveRotations_ をスケルトンへ反映します（ApplyAnimation の直後）。</summary>
		void ApplyJointAdditiveRotations();

		/// <summary>
		/// Compute Pipelineにリソースをバインドし、GPU上でスキニング計算を行うCompute Shader（Dispatch）を実行します。
		/// </summary>
		void DispatchSkinning();
	};
}
