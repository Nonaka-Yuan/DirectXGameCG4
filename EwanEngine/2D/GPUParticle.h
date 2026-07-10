#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <memory>
#include <cstdint>
#include "3D/Camera.h"
#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"

namespace EwanEngine {

	// GPU(Compute Shader)側で更新することを前提としたパーティクルシステム。
	// Particle2D（CPU側でTransformationMatrixを書き込むインスタンシング方式）とは別系統。
	//
	// 現段階では「描画パイプラインが正しく組めているか」の確認のみが目的のため、
	// Update()での実際のパーティクル運動計算（Compute Shaderディスパッチ）はまだ実装しない。
	class GPUParticle {
	public:
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
		};

		// GPU側のStructuredBuffer<Particle>と1:1でレイアウトを合わせること。
		// HLSLのパッキングルール（16バイト境界をまたぐ変数は押し出される）に合わせて
		// pad0を明示的に入れている。
		struct Particle {
			MyMath::Vector3 translate;   // offset 0  (12)
			MyMath::Vector3 scale;       // offset 16 (12)
			float lifeTime = 0.0f;       // offset 28 (4)  -> 32
			MyMath::Vector3 velocity;    // offset 32 (12)
			float currentTime = 0.0f;    // offset 44 (4)  -> 48
			MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f }; // offset 48 (16) -> 64
		};
		static_assert(sizeof(Particle) == 60, "GPUParticle::Particle のレイアウトがHLSL側と一致していません");

		// b0 : PerView（gPerView）
		struct PerView {
			MyMath::Matrix4x4 viewProjection;
			MyMath::Matrix4x4 billboardMatrix;
		};

		// b0(PS) : Material（描画確認用に最低限だけ用意）
		struct Material {
			MyMath::Vector4 color;
			MyMath::Matrix4x4 uvTransform;
		};

		static const uint32_t kMaxParticleCount = 1024;

		static std::unique_ptr<GPUParticle> Create(uint32_t textureHandle);
		void Initialize(uint32_t textureHandle);

		// TODO: Compute Shaderでのパーティクル更新は未実装。
		// 現段階ではPerView（カメラ行列）の更新のみ行う。
		void Update();

		void Draw(const Camera& camera);

		void SetTextureHandle(uint32_t textureHandle) { textureHandle_ = textureHandle; }
		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

		GPUParticle() = default;
		~GPUParticle() = default;

	private:
		void CreateVertexResource();
		void CreateParticleResource();
		void CreateParticleUAV();
		void CreateParticleSRV();
		void CreatePerViewResource();
		void CreateMaterialResource();

		void UpdatePerViewData(const Camera& camera);

	private:
		uint32_t textureHandle_ = 0;
		BlendMode blendMode_ = BlendMode::kNormal;

		uint32_t vertexCount_ = 6; // インデックスバッファを使わず6頂点で1枚の板ポリを構成

		// 頂点
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		// パーティクル本体（DEFAULTヒープ、UAV+SRV両対応）
		Microsoft::WRL::ComPtr<ID3D12Resource> particleResource_;
		uint32_t particleUavIndex_ = 0; // 将来のCompute Shader更新用（u0）
		uint32_t particleSrvIndex_ = 0; // VSからの読み取り用（t0）
		D3D12_GPU_DESCRIPTOR_HANDLE particleSrvHandleGPU_{};

		// PerView（カメラ行列）
		Microsoft::WRL::ComPtr<ID3D12Resource> perViewResource_;
		PerView* perViewData_ = nullptr;

		// Material（最低限の白色マテリアル）
		Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
		Material* materialData_ = nullptr;
	};

}