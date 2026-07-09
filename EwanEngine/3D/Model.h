#pragma once
#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"
#include "Animation/Animatior.h"
#include "Animation/Skeleton.h"
#include <d3d12.h>
#include <wrl.h>
#include <vector>
#include <string>
#include <memory>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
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

	struct MaterialData {
		std::string textureFilePath;
		MyMath::Vector3 uvScale = { 1.0f, 1.0f, 1.0f };
	};

	struct Node {
		MyMath::QuaternionTransform transform;
		MyMath::Matrix4x4 localMatrix;
		MyMath::Matrix4x4 worldMatrix;
		std::string name;
		std::vector<Node> children;
	};

	struct VertexWeightData {
		float weight;
		uint32_t vertexIndex;
	};

	struct JointWeightData {
		MyMath::Matrix4x4 inverseBindPoseMatrix;
		std::vector<VertexWeightData> vertexWeights;
	};

	const uint32_t kNumMaxInfluence = 4;
	struct VertexInfluence {
		std::array<float, kNumMaxInfluence> weights;
		std::array<int32_t, kNumMaxInfluence> jointIndices;
	};

	struct WellForGPU {
		MyMath::Matrix4x4 skeletonSpaceMatrix; // 位置用
		MyMath::Matrix4x4 skeletonSpaceInverseTransposeMatrix; // 法線用
	};

	struct SkinCluster {
		std::vector<MyMath::Matrix4x4> inverseBindPoseMatrices;
		Microsoft::WRL::ComPtr<ID3D12Resource> influenceResource;
		D3D12_VERTEX_BUFFER_VIEW influenceBufferView;
		std::span<VertexInfluence> mappedInfluence;
		Microsoft::WRL::ComPtr<ID3D12Resource> paletteResource;
		std::span<WellForGPU> mappedPalette;
		std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE> paletteSrvHandle;
		void Finalize() {
			paletteResource.Reset();
			influenceResource.Reset();
		}
	};

	struct ModelData {
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
			MyMath::Vector3 normal;
		};
		std::map<std::string, JointWeightData> skinClusterData;
		std::vector<VertexData> vertices;
		std::vector<uint32_t> indices;
		MaterialData material;
		Node rootNode;
	};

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

	struct ClothPoint {
		MyMath::Vector3 pos;      // 現在位置
		MyMath::Vector3 pre_pos;  // 前回の位置（Verlet用）/ 制約射影前の予測位置（PBD用）
		float weight;             // 重み（0.0なら固定点、1.0なら動く点）
		std::string anchorPartName = "";        // 空なら追従なし
		MyMath::Vector3 anchorLocalOffset = {}; // パーツローカル空間でのオフセット
		MyMath::Vector3 velocity = {};          // 明示的な速度（PBD用、Verletでは未使用）
	};

	struct ClothConstraint {
		int p1_index;       // 繋ぐ質点1のインデックス
		int p2_index;       // 繋ぐ質点2のインデックス
		float rest_length;  // バネの自然長（基準となる距離）
		ConstraintType type; // バネの種類
	};

	struct ClothWindField {
		bool isActive = false;
		MyMath::Vector3 direction = { 0.0f, 0.0f, 1.0f }; // 風の基本方向
		float baseStrength = 10.0f;                       // 基本的な風の強さ
		float gustiness = 5.0f;                           // 突風のゆらぎ幅（ノイズ）
		float frequency = 2.0f;                           // ゆらぎの速さ
		MyMath::AABB area = { {-10.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f} }; // 効果範囲
	};

	class Model {
	public:

		~Model();

		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
			MyMath::Vector3 normal;
		};

		struct Material {
			MyMath::Vector4 color;
			int32_t enableLighting;
			float shininess;
			float padding0[2];
			MyMath::Matrix4x4 uvTransform;
			float environmentCoefficient;
			float padding1[3];
		};

		static std::unique_ptr<Model> CreateFromOBJ(const std::string& modelName);
		static std::unique_ptr<Model> CreateFromGLTF(const std::string& modelName);

		void Initialize(const std::string& directoryPath, const std::string& filename);

		static std::unique_ptr<Model> CreateSphere(uint32_t textureHandle = 0);
		void InitializeSphere(uint32_t textureHandle);

		static std::unique_ptr<Model> CreateCloth(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle = 0);
		void InitializeCloth(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle);

		// --- 簡易マントの生成 ---
		static std::unique_ptr<Model> CreateSimpleCape(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle = 0);
		void InitializeSimpleCape(const MyMath::Vector2& size, uint32_t div, uint32_t textureHandle);

		void UpdateCloth(float dt, const MyMath::Vector3& gravity, const ClothWindField* windField = nullptr, const std::function<void(MyMath::Vector3&)>& collisionResolver = nullptr);

		void Update(WorldTransform& worldTransform, const Camera& camera);

		// 描画前処理
		static void PreDraw(BlendMode blendMode = BlendMode::kNormal);
		// 描画後処理
		static void PostDraw();

		// 描画（標準）
		void Draw(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor = nullptr);
		// 描画（テクスチャ差し替え版）
		void Draw(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor = nullptr);

		static void SetDefaultDirectionalLight(DirectionalLight* light) { defaultDirectionalLight_ = light; }
		void SetDirectionalLight(DirectionalLight* light) { directionalLight_ = light; }

		static void SetDefaultPointLight(PointLight* light) { defaultPointLight_ = light; }
		void SetPointLight(PointLight* light) { pointLight_ = light; }

		static void SetDefaultSpotLight(SpotLight* light) { defaultSpotLight_ = light; }
		void SetSpotLight(SpotLight* light) { spotLight_ = light; }

		void SetColor(const MyMath::Vector4& color);

		void SetShininess(float shininess);

		float GetShininess() const { return materialData ? materialData->shininess : 0.0f; }

		void SetEnvironmentTexture(uint32_t textureHandle) { environmentTextureHandle_ = textureHandle; }
		void SetEnvironmentCoefficient(float coefficient);


		const MyMath::Vector4& GetColor() const { return materialData->color; }
		ClothParameters& GetClothParams() { return clothParams_; }

		std::vector<ClothPoint>& GetClothPoints() { return clothPoints_; }
		uint32_t GetClothDiv() const { return clothDiv_; }

		static void Finalize();
		void Cleanup();

		void DrawWireframe(const WorldTransform& worldTransform, bool drawStructural = true, bool drawShear = false, bool drawBending = false);

		void PlayAnimation(const std::string& directoryPath, const std::string& filename);
		void DrawSkeleton(const WorldTransform& worldTransform) const;

	private:
		// リソース関連
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView{};

		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};
		UINT indexCount_ = 0;

		void CreateIndexResource(const ModelData& modelData);

		Microsoft::WRL::ComPtr<ID3D12Resource> materialResource;
		Material* materialData = nullptr;

		UINT vertexCount = 0;
		uint32_t textureHandle_ = 0;

		ModelData LoadModelFile(const std::string& directoryPath, const std::string& filename);
		MaterialData LoadMaterialTemplateFile(const std::string& directoryPath, const std::string& filename);

		static DirectionalLight* defaultDirectionalLight_;
		DirectionalLight* directionalLight_ = nullptr;

		static PointLight* defaultPointLight_;
		PointLight* pointLight_ = nullptr;

		static std::unique_ptr<PointLight> dummyPointLight_;

		std::unique_ptr<ObjectColor> defaultObjectColor_;

		static SpotLight* defaultSpotLight_;
		SpotLight* spotLight_ = nullptr;

		static std::unique_ptr<SpotLight> dummySpotLight_;

		std::vector<ClothPoint> clothPoints_;             // 質点の配列
		std::vector<ClothConstraint> clothConstraints_;   // バネ制約の配列
		uint32_t clothDiv_ = 0;                           // 分割数
		bool isSimpleCape_ = false;                       // 【追加】簡易マントモードかどうかのフラグ

		ClothParameters clothParams_;

		// 風のゆらぎ計算用のタイマー
		float clothTotalTime_ = 0.0f;

		// PBD実装（UpdateCloth()からdispatchされる）
		void UpdateClothPBD(float dt, const MyMath::Vector3& gravity, const ClothWindField* windField, const std::function<void(MyMath::Vector3&)>& collisionResolver);

		Node rootNode_;
		Node ReadNode(aiNode* node);
		// 階層構造を計算するための再帰関数
		void UpdateNodeRecursive(Node& node, const MyMath::Matrix4x4& parentMatrix);

		// アニメーション再生用
		Animation animation_;
		float animationTime_ = 0.0f;
		bool hasAnimation_ = false;

		Skeleton skeleton_;
		bool hasSkeleton_ = false;

		SkinCluster skinCluster_;
		SkinCluster CreateSkinCluster(const Skeleton& skeleton, const ModelData& modelData);

		uint32_t environmentTextureHandle_ = 0;

		// Compute Skinning用
		uint32_t inputVertexSrvIndex_ = 0;
		uint32_t influenceSrvIndex_ = 0;
		D3D12_GPU_DESCRIPTOR_HANDLE inputVertexSrvHandle_{};
		D3D12_GPU_DESCRIPTOR_HANDLE influenceSrvHandle_{};

		Microsoft::WRL::ComPtr<ID3D12Resource> outputVerticesResource_;
		D3D12_VERTEX_BUFFER_VIEW outputVertexBufferView_{};
		uint32_t outputUavIndex_ = 0;

		struct SkinningInformation { uint32_t numVertices; };
		Microsoft::WRL::ComPtr<ID3D12Resource> skinningInfoResource_;
		SkinningInformation* skinningInfoData_ = nullptr;

		void InitializeComputeSkinning();
		void DispatchSkinning();
	};
}