#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <string>
#include "EwanEngine\Math\MyMath.h"
#include "EwanEngine\Graphics\GraphicsPipeline.h"
#include <memory>
#include "EwanEngine\3D\ObjectColor.h"

namespace EwanEngine {
	class Sprite {
	public:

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

		static std::unique_ptr<Sprite> Create(uint32_t textureHandle, MyMath::Vector2 position);
		void Initialize(uint32_t textureHandle);

		static std::unique_ptr<Sprite> CreateTriangle(uint32_t textureHandle, MyMath::Vector2 position);
		void InitializeTriangle(uint32_t textureHandle);

		// 更新
		void Update();

		// 描画前処理
		static void PreDraw();

		// 描画後処理
		static void PostDraw();

		// 描画
		void Draw(uint32_t textureIndex);

		void DrawWithHandle(D3D12_GPU_DESCRIPTOR_HANDLE srvHandle, uint32_t myTextureIndex);

		// --- セッター・ゲッター ---
		void SetPosition(const MyMath::Vector2& position) { position_ = position; }
		const MyMath::Vector2& GetPosition() const { return position_; }

		void SetSize(const MyMath::Vector2& size) { size_ = size; }
		const MyMath::Vector2& GetSize() const { return size_; }

		void SetAnchorPoint(const MyMath::Vector2& anchorPoint) { anchorPoint_ = anchorPoint; }
		const MyMath::Vector2& GetAnchorPoint() const { return anchorPoint_; }

		void SetColor(const EwanEngine::ObjectColor& objectColor);

		void SetColor(const MyMath::Vector4& color);

		// UVの切り出し設定
		void SetTexBase(const MyMath::Vector2& texBase) { texBase_ = texBase; }
		const MyMath::Vector2& GetTexBase() const { return texBase_; }

		void SetTexSize(const MyMath::Vector2& texSize) { texSize_ = texSize; }
		const MyMath::Vector2& GetTexSize() const { return texSize_; }

		void SetPipelineType(PipelineType type) { pipelineType_ = type; }

		void SetTime(float time) { time_ = time; }
		void SetWaveAmplitudeY(float amplitude) { waveAmplitudeY_ = amplitude; }
		void SetWaveFrequencyY(float frequency) { waveFrequencyY_ = frequency; }
		void SetWaveAmplitudeX(float amplitude) { waveAmplitudeX_ = amplitude; }
		void SetWaveFrequencyX(float frequency) { waveFrequencyX_ = frequency; }

		void SetWaterTopY(float y) { waterTopY_ = y; }
		void SetIsReflection(bool isReflection) { isReflection_ = isReflection ? 1.0f : 0.0f; }

		float GetWaveAmplitudeY() const { return waveAmplitudeY_; }
		float GetWaveFrequencyY() const { return waveFrequencyY_; }
		float GetWaveAmplitudeX() const { return waveAmplitudeX_; }
		float GetWaveFrequencyX() const { return waveFrequencyX_; }

		float GetWaterTopY() const { return waterTopY_; }
		float GetReflection() const { return isReflection_; }

	private:

		MyMath::Vector2 position_ = { 0.0f, 0.0f };
		MyMath::Vector2 size_ = { 100.0f, 100.0f };
		MyMath::Vector2 anchorPoint_ = { 0.0f, 0.0f };
		MyMath::Vector2 texBase_ = { 0.0f, 0.0f };
		MyMath::Vector2 texSize_ = { 1.0f, 1.0f };
		std::unique_ptr<ObjectColor> objectColor_;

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

		// 頂点バッファ関連
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView{};

		// インデックスバッファ関連
		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource;
		D3D12_INDEX_BUFFER_VIEW indexBufferView{};

		// マテリアル関連
		Microsoft::WRL::ComPtr<ID3D12Resource> materialResource;
		Material* materialData = nullptr;

		// 行列関連
		Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource;
	};
}
