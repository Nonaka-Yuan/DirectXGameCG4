#pragma once
#include "3D/ObjectColor.h"
#include "3D/Camera.h"
#include "Graphics/GraphicsPipeline.h"
#include <d3d12.h>
#include <wrl.h>
#include <memory>
#include <vector>

namespace EwanEngine {

	class Primitive {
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

		// このPrimitiveが今どの形状として振る舞っているか
		enum class ShapeType {
			kRing,
			kCylinder,
		};

		// リングをどの空間に配置するか
		enum class RingMode {
			kFlat3D,      // 地面などに水平に広がるリング（魔法陣・爆風の輪）
			kBillboard2D, // カメラ正面を向くリング（斬撃・衝撃波）
		};

		struct RingDesc {
			float innerRadius = 0.5f;   // 内径
			float outerRadius = 1.0f;   // 外径
			uint32_t segments = 32;     // 分割数（多いほど滑らかな円になる）
			RingMode mode = RingMode::kBillboard2D;
		};

		// Cylinder用の設定。radiusTop/radiusBottomを変えればコーンにも流用可
		struct CylinderDesc {
			float radiusTop = 1.0f;
			float radiusBottom = 1.0f;
			float height = 2.0f;
			uint32_t segments = 16;
		};

		static std::unique_ptr<Primitive> CreateRing(const RingDesc& desc, uint32_t textureHandle);
		static std::unique_ptr<Primitive> CreateCylinder(const CylinderDesc& desc, uint32_t textureHandle);

		void Initialize(const RingDesc& desc, uint32_t textureHandle);
		void Initialize(const CylinderDesc& desc, uint32_t textureHandle);

		void Update();
		void Draw(const Camera& camera);

		// duration秒かけてスケールとアルファを補間しながら再生する（ヒットエフェクト的な使い方向け）
		void Play(float duration, float startScale = 0.5f, float endScale = 2.0f, float startAlpha = 1.0f, float endAlpha = 0.0f);
		bool IsPlaying() const { return isPlaying_; }
		bool IsFinished() const { return finished_; }

		ShapeType GetShapeType() const { return shapeType_; }

		// モード切り替え（Ring限定。形状が変わるため頂点バッファを再生成する）
		void SetMode(RingMode mode);
		RingMode GetMode() const { return ringDesc_.mode; }

		void SetPosition(const MyMath::Vector3& position) { position_ = position; }
		const MyMath::Vector3& GetPosition() const { return position_; }

		void SetRotation(const MyMath::Vector3& rotation) { rotation_ = rotation; }
		void SetScale(float scale) { scale_ = scale; }

		void SetUVScrollSpeed(const MyMath::Vector2& speed) { uvScrollSpeed_ = speed; }
		const MyMath::Vector2& GetUVScrollSpeed() const { return uvScrollSpeed_; }

		// Play()中はここで指定したアルファとPlay側のstart/endAlphaを掛け合わせて使う
		void SetColor(const MyMath::Vector4& color);
		MyMath::Vector4 GetColor() const;

		void SetTextureHandle(uint32_t textureHandle) { textureHandle_ = textureHandle; }

		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }
		BlendMode GetBlendMode() const { return blendMode_; }

		Primitive() = default;
		~Primitive() = default;

	private:
		void InitializeCommon(uint32_t textureHandle);

		void GenerateMesh();
		void GenerateRingMesh();
		void GenerateCylinderMesh();

		void CreateVertexResource();
		void CreateIndexResource();
		void CreateMaterialResource();
		void CreateInstancingResource();
		void CreateInstancingSRV();

		void UpdateMaterialData();
		void UpdateInstancingData(const Camera& camera);
		void UpdateObjectColor();

		MyMath::Matrix4x4 MakeWorldMatrix(const Camera& camera) const;
		MyMath::Matrix4x4 MakeWVP(const Camera& camera) const;

	private:
		ShapeType shapeType_ = ShapeType::kRing;
		RingDesc ringDesc_;
		CylinderDesc cylinderDesc_;

		uint32_t textureHandle_ = 0;

		uint32_t vertexCount_ = 0;
		uint32_t indexCount_ = 0;

		std::vector<VertexData> vertices_;
		std::vector<uint32_t> indices_;

		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

		Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
		Material* materialData_ = nullptr;

		// インスタンス数1固定。Particle2D用パイプラインと同じ頂点レイアウト・
		// ルートシグネチャを流用するためにこの形をとっている
		static constexpr uint32_t kInstanceCount = 1;
		Microsoft::WRL::ComPtr<ID3D12Resource> instancingResource_;
		TransformationMatrix* instancingData_ = nullptr;
		uint32_t instancingSrvIndex_ = 0;
		D3D12_GPU_DESCRIPTOR_HANDLE instancingSrvHandleGPU_{};

		BlendMode blendMode_ = BlendMode::kAdd;

		MyMath::Vector3 position_ = { 0.0f, 0.0f, 0.0f };
		MyMath::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };
		float scale_ = 1.0f;

		// 色管理は全部ObjectColorに集約
		std::unique_ptr<ObjectColor> objectColor_;
		MyMath::Vector4 baseColor_ = { 1.0f, 1.0f, 1.0f, 1.0f }; // SetColorで設定された基準色
		float currentAlpha_ = 1.0f; // Play()のアニメーションで上書きされる現在のアルファ

		// 再生制御
		bool isPlaying_ = false;
		bool finished_ = true;
		float duration_ = 1.0f;
		float currentTime_ = 0.0f;
		float startScale_ = 1.0f;
		float endScale_ = 1.0f;
		float startAlpha_ = 1.0f;
		float endAlpha_ = 0.0f;

		MyMath::Vector2 uvScrollSpeed_ = { 0.0f, 0.0f };
		MyMath::Vector2 uvOffset_ = { 0.0f, 0.0f };   

	};

}