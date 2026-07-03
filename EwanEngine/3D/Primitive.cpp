#include "Primitive.h"
#include "Base/DirectXCommon.h"
#include "Graphics/TextureManager.h"
#include <numbers>
#include <cmath>
#include <cassert>
#include <algorithm>

using namespace MyMath;

namespace EwanEngine {

	std::unique_ptr<Primitive> Primitive::CreateRing(const RingDesc& desc, uint32_t textureHandle) {
		auto primitive = std::make_unique<Primitive>();
		primitive->Initialize(desc, textureHandle);
		return primitive;
	}

	std::unique_ptr<Primitive> Primitive::CreateCylinder(const CylinderDesc& desc, uint32_t textureHandle) {
		auto primitive = std::make_unique<Primitive>();
		primitive->Initialize(desc, textureHandle);
		return primitive;
	}

	void Primitive::Initialize(const RingDesc& desc, uint32_t textureHandle) {
		shapeType_ = ShapeType::kRing;
		ringDesc_ = desc;
		InitializeCommon(textureHandle);
	}

	void Primitive::Initialize(const CylinderDesc& desc, uint32_t textureHandle) {
		shapeType_ = ShapeType::kCylinder;
		cylinderDesc_ = desc;
		InitializeCommon(textureHandle);
	}

	void Primitive::InitializeCommon(uint32_t textureHandle) {
		textureHandle_ = textureHandle;

		GenerateMesh();
		CreateVertexResource();
		CreateIndexResource();
		CreateMaterialResource();
		CreateInstancingResource();
		CreateInstancingSRV();

		objectColor_ = std::make_unique<ObjectColor>();
		objectColor_->Initialize();
		objectColor_->SetColor(baseColor_);
	}

	void Primitive::GenerateMesh() {
		switch (shapeType_) {
		case ShapeType::kRing:
			GenerateRingMesh();
			break;
		case ShapeType::kCylinder:
			GenerateCylinderMesh();
			break;
		}
	}

	void Primitive::GenerateRingMesh() {
		vertices_.clear();
		indices_.clear();

		const uint32_t segments = (std::max)(3u, ringDesc_.segments);
		const float inner = ringDesc_.innerRadius;
		const float outer = ringDesc_.outerRadius;

		vertices_.reserve((segments + 1) * 2);

		for (uint32_t i = 0; i <= segments; ++i) {
			float t = static_cast<float>(i) / static_cast<float>(segments);
			float angle = t * std::numbers::pi_v<float> *2.0f;
			float c = std::cos(angle);
			float s = std::sin(angle);

			VertexData outerVertex{};
			VertexData innerVertex{};

			if (ringDesc_.mode == RingMode::kFlat3D) {
				// XZ平面（地面）に水平に広がるリング
				outerVertex.position = { c * outer, 0.0f, s * outer, 1.0f };
				innerVertex.position = { c * inner, 0.0f, s * inner, 1.0f };
			} else {
				// ローカルXY平面（Draw時にビルボード変換される）
				outerVertex.position = { c * outer, s * outer, 0.0f, 1.0f };
				innerVertex.position = { c * inner, s * inner, 0.0f, 1.0f };
			}

			// U:円周方向 V:外周(0)〜内周(1)　※放射状グラデーションのテクスチャを想定
			outerVertex.texcoord = { t, 0.0f };
			innerVertex.texcoord = { t, 1.0f };

			vertices_.push_back(outerVertex);
			vertices_.push_back(innerVertex);
		}

		for (uint32_t i = 0; i < segments; ++i) {
			uint32_t outerCurrent = i * 2;
			uint32_t innerCurrent = i * 2 + 1;
			uint32_t outerNext = (i + 1) * 2;
			uint32_t innerNext = (i + 1) * 2 + 1;

			indices_.push_back(outerCurrent);
			indices_.push_back(innerCurrent);
			indices_.push_back(outerNext);

			indices_.push_back(outerNext);
			indices_.push_back(innerCurrent);
			indices_.push_back(innerNext);
		}

		vertexCount_ = static_cast<uint32_t>(vertices_.size());
		indexCount_ = static_cast<uint32_t>(indices_.size());
	}

	void Primitive::GenerateCylinderMesh() {
		vertices_.clear();
		indices_.clear();

		const uint32_t segments = (std::max)(3u, cylinderDesc_.segments);
		const float radiusTop = cylinderDesc_.radiusTop;
		const float radiusBottom = cylinderDesc_.radiusBottom;
		const float halfHeight = cylinderDesc_.height * 0.5f;

		// ---- 側面 ----
		vertices_.reserve((segments + 1) * 2);

		for (uint32_t i = 0; i <= segments; ++i) {
			float t = static_cast<float>(i) / static_cast<float>(segments);
			float angle = t * std::numbers::pi_v<float> *2.0f;
			float c = std::cos(angle);
			float s = std::sin(angle);

			VertexData topVertex{};
			VertexData bottomVertex{};

			// Y軸を中心軸とした円柱（ローカル空間）
			topVertex.position = { c * radiusTop, halfHeight, s * radiusTop, 1.0f };
			bottomVertex.position = { c * radiusBottom, -halfHeight, s * radiusBottom, 1.0f };

			// U:円周方向 V:上(0)〜下(1)
			topVertex.texcoord = { t, 0.0f };
			bottomVertex.texcoord = { t, 1.0f };

			vertices_.push_back(topVertex);
			vertices_.push_back(bottomVertex);
		}

		for (uint32_t i = 0; i < segments; ++i) {
			uint32_t topCurrent = i * 2;
			uint32_t bottomCurrent = i * 2 + 1;
			uint32_t topNext = (i + 1) * 2;
			uint32_t bottomNext = (i + 1) * 2 + 1;

			indices_.push_back(topCurrent);
			indices_.push_back(bottomCurrent);
			indices_.push_back(topNext);

			indices_.push_back(topNext);
			indices_.push_back(bottomCurrent);
			indices_.push_back(bottomNext);
		}

		// ---- 上下のフタ（任意） ----
		if (cylinderDesc_.hasCaps) {
			// 天面
			uint32_t topCenterIndex = static_cast<uint32_t>(vertices_.size());
			VertexData topCenter{};
			topCenter.position = { 0.0f, halfHeight, 0.0f, 1.0f };
			topCenter.texcoord = { 0.5f, 0.5f };
			vertices_.push_back(topCenter);

			uint32_t topRingStart = static_cast<uint32_t>(vertices_.size());
			for (uint32_t i = 0; i <= segments; ++i) {
				float t = static_cast<float>(i) / static_cast<float>(segments);
				float angle = t * std::numbers::pi_v<float> *2.0f;
				VertexData v{};
				v.position = { std::cos(angle) * radiusTop, halfHeight, std::sin(angle) * radiusTop, 1.0f };
				v.texcoord = { 0.5f + std::cos(angle) * 0.5f, 0.5f + std::sin(angle) * 0.5f };
				vertices_.push_back(v);
			}
			for (uint32_t i = 0; i < segments; ++i) {
				indices_.push_back(topCenterIndex);
				indices_.push_back(topRingStart + i);
				indices_.push_back(topRingStart + i + 1);
			}

			// 底面
			uint32_t bottomCenterIndex = static_cast<uint32_t>(vertices_.size());
			VertexData bottomCenter{};
			bottomCenter.position = { 0.0f, -halfHeight, 0.0f, 1.0f };
			bottomCenter.texcoord = { 0.5f, 0.5f };
			vertices_.push_back(bottomCenter);

			uint32_t bottomRingStart = static_cast<uint32_t>(vertices_.size());
			for (uint32_t i = 0; i <= segments; ++i) {
				float t = static_cast<float>(i) / static_cast<float>(segments);
				float angle = t * std::numbers::pi_v<float> *2.0f;
				VertexData v{};
				v.position = { std::cos(angle) * radiusBottom, -halfHeight, std::sin(angle) * radiusBottom, 1.0f };
				v.texcoord = { 0.5f + std::cos(angle) * 0.5f, 0.5f + std::sin(angle) * 0.5f };
				vertices_.push_back(v);
			}
			// 底面は法線が逆向きになるよう巻き順を逆にする
			for (uint32_t i = 0; i < segments; ++i) {
				indices_.push_back(bottomCenterIndex);
				indices_.push_back(bottomRingStart + i + 1);
				indices_.push_back(bottomRingStart + i);
			}
		}

		vertexCount_ = static_cast<uint32_t>(vertices_.size());
		indexCount_ = static_cast<uint32_t>(indices_.size());
	}

	void Primitive::CreateVertexResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		vertexResource_ = dxCommon->CreateBufferResource(sizeof(VertexData) * vertexCount_);
		vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::copy(vertices_.begin(), vertices_.end(), vertexData);
		vertexResource_->Unmap(0, nullptr);
	}

	void Primitive::CreateIndexResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		indexResource_ = dxCommon->CreateBufferResource(sizeof(uint32_t) * indexCount_);
		indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
		indexBufferView_.SizeInBytes = sizeof(uint32_t) * indexCount_;
		indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* indexData = nullptr;
		indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData));
		std::copy(indices_.begin(), indices_.end(), indexData);
		indexResource_->Unmap(0, nullptr);
	}

	void Primitive::CreateMaterialResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		materialResource_ = dxCommon->CreateBufferResource(sizeof(Material));
		materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

		materialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData_->uvTransform = MakeIdentity4x4();
	}

	void Primitive::CreateInstancingResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		instancingResource_ = dxCommon->CreateBufferResource(sizeof(TransformationMatrix) * kInstanceCount);
		instancingResource_->Map(0, nullptr, reinterpret_cast<void**>(&instancingData_));

		instancingData_[0].WVP = MakeIdentity4x4();
		instancingData_[0].color = { 1.0f, 1.0f, 1.0f, 1.0f };
	}

	void Primitive::CreateInstancingSRV() {
		auto* dxCommon = DirectXCommon::GetInstance();

		instancingSrvIndex_ = dxCommon->AllocateSrvIndex();

		dxCommon->CreateBufferSRV(
			instancingResource_.Get(),
			instancingSrvIndex_,
			kInstanceCount,
			sizeof(TransformationMatrix)
		);

		instancingSrvHandleGPU_ = dxCommon->GetSrvGPUHandle(instancingSrvIndex_);
	}

	void Primitive::SetMode(RingMode mode) {
		if (shapeType_ != ShapeType::kRing) {
			return; // Cylinderには意味がないので無視
		}
		if (ringDesc_.mode == mode) {
			return;
		}
		ringDesc_.mode = mode;
		// 形状（頂点の並ぶ平面）が変わるので作り直す
		GenerateMesh();
		CreateVertexResource();
		CreateIndexResource();
	}

	void Primitive::SetColor(const MyMath::Vector4& color) {
		baseColor_ = color;
		if (!isPlaying_) {
			currentAlpha_ = baseColor_.w;
		}
		UpdateObjectColor();
	}

	MyMath::Vector4 Primitive::GetColor() const {
		return objectColor_ ? objectColor_->GetColor() : baseColor_;
	}

	void Primitive::UpdateObjectColor() {
		if (!objectColor_) {
			return;
		}
		objectColor_->SetColor({ baseColor_.x, baseColor_.y, baseColor_.z, currentAlpha_ });
	}

	void Primitive::Play(float duration, float startScale, float endScale, float startAlpha, float endAlpha) {
		duration_ = (std::max)(0.0001f, duration);
		startScale_ = startScale;
		endScale_ = endScale;
		startAlpha_ = startAlpha;
		endAlpha_ = endAlpha;

		currentTime_ = 0.0f;
		scale_ = startScale_;
		currentAlpha_ = startAlpha_;
		UpdateObjectColor();

		isPlaying_ = true;
		finished_ = false;
	}

	void Primitive::Update() {
		if (!isPlaying_) {
			return;
		}

		const float kDeltaTime = 1.0f / 60.0f;
		currentTime_ += kDeltaTime;

		float t = (std::min)(1.0f, currentTime_ / duration_);

		scale_ = startScale_ + (endScale_ - startScale_) * t;
		currentAlpha_ = startAlpha_ + (endAlpha_ - startAlpha_) * t;
		UpdateObjectColor();

		if (t >= 1.0f) {
			isPlaying_ = false;
			finished_ = true;
		}
	}

	void Primitive::UpdateMaterialData() {
		if (materialData_ == nullptr) {
			return;
		}
		materialData_->uvTransform = MakeIdentity4x4();
	}

	MyMath::Matrix4x4 Primitive::MakeWorldMatrix(const Camera& camera) const {
		Matrix4x4 matScale = MakeScaleMatrix({ scale_, scale_, scale_ });
		Matrix4x4 matTranslate = MakeTranslateMatrix(position_);

		// ビルボードになるのは「Ring かつ kBillboard2D」のときだけ。
		// Cylinderや地面のRingは通常の3D回転を使う
		const bool useBillboard = (shapeType_ == ShapeType::kRing && ringDesc_.mode == RingMode::kBillboard2D);

		if (useBillboard) {
			// カメラのView行列から回転成分だけを取り出してビルボード化（Particle2Dと同じ考え方）
			Matrix4x4 matRotate = MakeRotateZMatrix(rotation_.z);

			Matrix4x4 matBillboard = MakeIdentity4x4();
			matBillboard.m[0][0] = camera.matView.m[0][0];
			matBillboard.m[0][1] = camera.matView.m[1][0];
			matBillboard.m[0][2] = camera.matView.m[2][0];

			matBillboard.m[1][0] = camera.matView.m[0][1];
			matBillboard.m[1][1] = camera.matView.m[1][1];
			matBillboard.m[1][2] = camera.matView.m[2][1];

			matBillboard.m[2][0] = camera.matView.m[0][2];
			matBillboard.m[2][1] = camera.matView.m[1][2];
			matBillboard.m[2][2] = camera.matView.m[2][2];

			return Multiply(matScale, Multiply(matRotate, Multiply(matBillboard, matTranslate)));
		} else {
			// 地面のRing・Cylinder共通：通常の3D回転（XYZすべて自由に傾けられる）
			Matrix4x4 matRotateX = MakeRotateXMatrix(rotation_.x);
			Matrix4x4 matRotateY = MakeRotateYMatrix(rotation_.y);
			Matrix4x4 matRotateZ = MakeRotateZMatrix(rotation_.z);
			Matrix4x4 matRotate = Multiply(matRotateX, Multiply(matRotateY, matRotateZ));

			return Multiply(matScale, Multiply(matRotate, matTranslate));
		}
	}

	MyMath::Matrix4x4 Primitive::MakeWVP(const Camera& camera) const {
		Matrix4x4 matWorld = MakeWorldMatrix(camera);
		return Multiply(matWorld, Multiply(camera.matView, camera.matProjection));
	}

	void Primitive::UpdateInstancingData(const Camera& camera) {
		instancingData_[0].WVP = MakeWVP(camera);
		instancingData_[0].color = objectColor_ ? objectColor_->GetColor() : baseColor_;
	}

	void Primitive::Draw(const Camera& camera) {
		UpdateMaterialData();
		UpdateInstancingData(camera);

		auto* commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kParticle2D)
		);
		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kParticle2D, blendMode_)
		);

		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		commandList->IASetIndexBuffer(&indexBufferView_);

		commandList->SetGraphicsRootConstantBufferView(0, materialResource_->GetGPUVirtualAddress());
		commandList->SetGraphicsRootDescriptorTable(1, instancingSrvHandleGPU_);

		D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle_);
		commandList->SetGraphicsRootDescriptorTable(2, textureHandle);

		commandList->DrawIndexedInstanced(indexCount_, kInstanceCount, 0, 0, 0);
	}
}