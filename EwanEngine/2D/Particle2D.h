#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <memory>
#include <vector>
#include <random>
#include "3D/Camera.h"
#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"
#include "3D/ObjectColor.h"

namespace EwanEngine {

	class Particle2D {
	public:
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
		};

		struct Material {
			MyMath::Vector4 color;
			MyMath::Matrix4x4 uvTransform;
		};

		struct TransformationMatrix {
			MyMath::Matrix4x4 WVP;
			MyMath::Vector4 color;
		};

		// 描画空間のモード
		enum class ParticleSpace {
			k2D,          // スクリーン空間
			k3D_Billboard // 3Dワールド空間 + ビルボード
		};

		enum class EasingType {
			Linear,
			EaseIn,
			EaseOut,
		};

		struct Particle {
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
			MyMath::Vector3 velocity = { 0.0f, 0.0f, 0.0f };
			MyMath::Vector2 scale={ 1.0f, 1.0f };
			float rotation = 0.0f;      
			float rotationSpeed = 0.0f;
			float lifeTime = 0.0f;
			float currentTime = 0.0f;
			MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
			bool isActive = false;
			EasingType easingType = EasingType::EaseIn;
		};

		struct ParticleCS {
			MyMath::Vector3 translate;
			MyMath::Vector3 scale;
			float lifeTime;
			MyMath::Vector3 velocity;
			float currentTime;
			MyMath::Vector4 color;
		};

		struct PerView {
			MyMath::Matrix4x4 viewProjection;
			MyMath::Matrix4x4 billboardMatrix;
		};

		struct Emitter {
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f }; 
			uint32_t count = 1; // 発生数
			float frequency = 0.1f ; // 発生頻度
			float frequencyTime = 0.0f; // 頻度用時刻

			MyMath::Vector3 minVelocity = { -1.0f, -1.0f, -1.0f }; // 最小初速
			MyMath::Vector3 maxVelocity = { 1.0f,  1.0f,  1.0f }; // 最大初速

			MyMath::Vector2 minScale = { 1.0f, 1.0f };             // 最小サイズ
			MyMath::Vector2 maxScale = { 1.0f, 1.0f };             // 最大サイズ

			float minRotation = 0.0f;                              // 最小初期回転角（ラジアン）
			float maxRotation = 0.0f;                              // 最大初期回転角（ラジアン）

			float minRotationSpeed = 0.0f;                         // 最小回転速度
			float maxRotationSpeed = 0.0f;                         // 最大回転速度

			float minLifeTime = 1.0f;                              // 最小寿命（秒）
			float maxLifeTime = 1.0f;                              // 最大寿命（秒）

			MyMath::Vector4 minColor = { 1.0f, 1.0f, 1.0f, 1.0f }; // 最小色（ランダム範囲）
			MyMath::Vector4 maxColor = { 1.0f, 1.0f, 1.0f, 1.0f }; // 最大色（ランダム範囲）

			EasingType easingType = EasingType::EaseIn;
		};

		struct AccelerationField {
			MyMath::Vector3 acceleration; // 加速度
			MyMath::AABB area; // 効果範囲（AABB）
		};

		static std::unique_ptr<Particle2D> Create(uint32_t textureHandle);
		void Initialize(uint32_t textureHandle);

		void Update();
		void Draw(const Camera& camera);

		// 粒子発生
		void EmitParticle(const MyMath::Vector3& position, const MyMath::Vector3& velocity, const MyMath::Vector2& scale, float rotation, float rotationSpeed, float lifeTime, const MyMath::Vector4& color, EasingType easingType = EasingType::EaseIn);
		void Emit2D(const MyMath::Vector2& position, const MyMath::Vector2& velocity,const MyMath::Vector2& scale, float lifeTime, const MyMath::Vector4& color);
		void Emit3D(const MyMath::Vector3& position, const MyMath::Vector3& velocity, const MyMath::Vector2& scale, float lifeTime, const MyMath::Vector4& color); 
		
		void UpdateEmitter(Emitter& emitter);
		void Clear();

		void SetSpaceMode(ParticleSpace mode) { spaceMode_ = mode; }

		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }
		BlendMode GetBlendMode() const { return blendMode_; }

		// 設定

		void SetColor(const EwanEngine::ObjectColor& objectColor);

		void SetColor(const MyMath::Vector4& color);
		
		MyMath::Vector4 GetRandomColor() { return { distColor_(mt_), distColor_(mt_), distColor_(mt_), 1.0f }; }

		MyMath::Vector4 GetRandomColorInRange(const MyMath::Vector4& center, float range);

		void SetTextureHandle(uint32_t textureHandle) { textureHandle_ = textureHandle; }

		// 必要なら外から最大数を変えられるようにする
		void SetMaxInstanceCount(uint32_t count);

		// publicメンバに追加
		void ApplyAccelerationField(const AccelerationField& field);

		// デバック
		static void DrawDebugEmitter(const Emitter& emitter);
		static void DrawDebugAccelerationField(const AccelerationField& field);

		Particle2D() = default;
		~Particle2D() = default;
	private:

		void CreateVertexResource();
		void CreateIndexResource();
		void CreateMaterialResource();
		void CreateInstancingResource();
		void CreateInstancingSRV();

		void UpdateMaterialData();
		void UpdateInstancingData(const Camera& camera);

		float CalculateEasing(float t, EasingType type);

		MyMath::Matrix4x4 MakeWorldMatrix(const Particle& particle) const;
		MyMath::Matrix4x4 MakeWVP(const Particle& particle, const Camera& camera) const;

	private:
		ParticleSpace spaceMode_ = ParticleSpace::k3D_Billboard;
		static const uint32_t kDefaultMaxInstanceCount = 100;

		uint32_t textureHandle_ = 0;
		uint32_t maxInstanceCount_ = kDefaultMaxInstanceCount;
		uint32_t activeInstanceCount_ = 0;

		std::unique_ptr<ObjectColor> objectColor_;

		uint32_t vertexCount_ = 4;
		uint32_t indexCount_ = 6;

		std::vector<Particle> particles_;

		// 頂点
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		// インデックス
		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

		// マテリアル
		Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
		Material* materialData_ = nullptr;

		// インスタンシング用
		Microsoft::WRL::ComPtr<ID3D12Resource> instancingResource_;
		TransformationMatrix* instancingData_ = nullptr;

		uint32_t instancingSrvIndex_ = 0;
		D3D12_GPU_DESCRIPTOR_HANDLE instancingSrvHandleGPU_{};

		BlendMode blendMode_ = BlendMode::kNormal;

		// 乱数生成器の準備
		std::mt19937 mt_{ std::random_device{}() };
		std::uniform_real_distribution<float> distColor_{ 0.0f, 1.0f };
	};

}