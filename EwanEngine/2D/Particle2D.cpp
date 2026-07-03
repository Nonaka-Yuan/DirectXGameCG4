#include "Particle2D.h"
#include "base/DirectXCommon.h"
#include "3D/PrimitiveDrawer.h"
#include "Graphics/TextureManager.h"
#include "Physics/CollisionFunction.h"
#include <cassert>
#include <algorithm>


using namespace MyMath;

namespace EwanEngine {

	std::unique_ptr<Particle2D> Particle2D::Create(uint32_t textureHandle) {
		auto particle = std::make_unique<Particle2D>();
		particle->Initialize(textureHandle);
		return particle;
	}

	void Particle2D::Initialize(uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		particles_.assign(maxInstanceCount_, Particle{});

		CreateVertexResource();
		CreateIndexResource();
		CreateMaterialResource();
		CreateInstancingResource();
		CreateInstancingSRV();

		objectColor_ = std::make_unique<ObjectColor>();
		objectColor_->Initialize();
	}

	void Particle2D::CreateVertexResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		vertexResource_ = dxCommon->CreateBufferResource(sizeof(VertexData) * vertexCount_);
		vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));

		vertexData[0].position = { -0.5f,  0.5f, 0.0f, 1.0f };
		vertexData[0].texcoord = { 0.0f, 1.0f };

		vertexData[1].position = { -0.5f, -0.5f, 0.0f, 1.0f };
		vertexData[1].texcoord = { 0.0f, 0.0f };

		vertexData[2].position = { 0.5f,  0.5f, 0.0f, 1.0f };
		vertexData[2].texcoord = { 1.0f, 1.0f };

		vertexData[3].position = { 0.5f, -0.5f, 0.0f, 1.0f };
		vertexData[3].texcoord = { 1.0f, 0.0f };

		vertexResource_->Unmap(0, nullptr);
	}

	void Particle2D::CreateIndexResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		indexResource_ = dxCommon->CreateBufferResource(sizeof(uint32_t) * indexCount_);
		indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
		indexBufferView_.SizeInBytes = sizeof(uint32_t) * indexCount_;
		indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* indexData = nullptr;
		indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData));

		indexData[0] = 0;
		indexData[1] = 1;
		indexData[2] = 2;
		indexData[3] = 1;
		indexData[4] = 3;
		indexData[5] = 2;

		indexResource_->Unmap(0, nullptr);
	}

	void Particle2D::CreateMaterialResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		materialResource_ = dxCommon->CreateBufferResource(sizeof(Material));
		materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

		materialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData_->uvTransform = MakeIdentity4x4();
	}

	void Particle2D::CreateInstancingResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		instancingResource_ = dxCommon->CreateBufferResource(sizeof(TransformationMatrix) * maxInstanceCount_);
		instancingResource_->Map(0, nullptr, reinterpret_cast<void**>(&instancingData_));

		for (uint32_t i = 0; i < maxInstanceCount_; ++i) {
			instancingData_[i].WVP = MakeIdentity4x4();
			instancingData_[i].color = { 1.0f, 1.0f, 1.0f, 1.0f };
		}
	}

	void Particle2D::CreateInstancingSRV() {
		auto* dxCommon = DirectXCommon::GetInstance();

		instancingSrvIndex_ = dxCommon->AllocateSrvIndex();

		dxCommon->CreateBufferSRV(
			instancingResource_.Get(),
			instancingSrvIndex_,
			maxInstanceCount_,
			sizeof(TransformationMatrix)
		);

		instancingSrvHandleGPU_ = dxCommon->GetSrvGPUHandle(instancingSrvIndex_);
	}

	Vector4 Particle2D::GetRandomColorInRange(const Vector4& center, float range) {
		auto Clamp = [](float val) { return (std::max)(0.0f, (std::min)(1.0f, val)); };

		return {
			Clamp(center.x + (distColor_(mt_) * 2.0f - 1.0f) * range),
			Clamp(center.y + (distColor_(mt_) * 2.0f - 1.0f) * range),
			Clamp(center.z + (distColor_(mt_) * 2.0f - 1.0f) * range),
			center.w // アルファは固定
		};
	}

	void Particle2D::SetMaxInstanceCount(uint32_t count) {
		maxInstanceCount_ = (count == 0) ? 1u : count;
		particles_.assign(maxInstanceCount_, Particle{});

		if (materialData_ != nullptr) {
			CreateInstancingResource();
			CreateInstancingSRV();
		}
	}

	void Particle2D::ApplyAccelerationField(const AccelerationField& field) {
		for (auto& particle : particles_) {
			if (!particle.isActive) continue;

			// パーティクルの位置がフィールドの範囲(AABB)内にあるか判定
			if (CollisionFunction::IsCollisionAABBToPoint(field.area, particle.position)) {
				particle.velocity += field.acceleration;
			}
		}
	}

	void Particle2D::DrawDebugEmitter(const Emitter& emitter) {
		auto* drawer = PrimitiveDrawer::GetInstance();
		Vector3 pos = emitter.position;

		// エミッターの位置を分かりやすくするために、XYZ軸方向の短い線（クロスヘア）を描画
		float size = 0.5f;
		Vector4 colorRed = { 1.0f, 0.0f, 0.0f, 1.0f }; // X軸
		Vector4 colorGreen = { 0.0f, 1.0f, 0.0f, 1.0f }; // Y軸
		Vector4 colorBlue = { 0.0f, 0.0f, 1.0f, 1.0f }; // Z軸

		drawer->DrawLine3d({ pos.x - size, pos.y, pos.z }, { pos.x + size, pos.y, pos.z }, colorRed);
		drawer->DrawLine3d({ pos.x, pos.y - size, pos.z }, { pos.x, pos.y + size, pos.z }, colorGreen);
		drawer->DrawLine3d({ pos.x, pos.y, pos.z - size }, { pos.x, pos.y, pos.z + size }, colorBlue);
	}

	void Particle2D::DrawDebugAccelerationField(const AccelerationField& field) {
		auto* drawer = PrimitiveDrawer::GetInstance();
		Vector3 min = field.area.min;
		Vector3 max = field.area.max;

		// フィールドの範囲を黄色のワイヤーフレームで描画
		Vector4 color = { 1.0f, 1.0f, 0.0f, 1.0f };

		// 底面 (Bottom face)
		drawer->DrawLine3d({ min.x, min.y, min.z }, { max.x, min.y, min.z }, color);
		drawer->DrawLine3d({ max.x, min.y, min.z }, { max.x, min.y, max.z }, color);
		drawer->DrawLine3d({ max.x, min.y, max.z }, { min.x, min.y, max.z }, color);
		drawer->DrawLine3d({ min.x, min.y, max.z }, { min.x, min.y, min.z }, color);

		// 天面 (Top face)
		drawer->DrawLine3d({ min.x, max.y, min.z }, { max.x, max.y, min.z }, color);
		drawer->DrawLine3d({ max.x, max.y, min.z }, { max.x, max.y, max.z }, color);
		drawer->DrawLine3d({ max.x, max.y, max.z }, { min.x, max.y, max.z }, color);
		drawer->DrawLine3d({ min.x, max.y, max.z }, { min.x, max.y, min.z }, color);

		// 縦の接続線 (Vertical lines)
		drawer->DrawLine3d({ min.x, min.y, min.z }, { min.x, max.y, min.z }, color);
		drawer->DrawLine3d({ max.x, min.y, min.z }, { max.x, max.y, min.z }, color);
		drawer->DrawLine3d({ max.x, min.y, max.z }, { max.x, max.y, max.z }, color);
		drawer->DrawLine3d({ min.x, min.y, max.z }, { min.x, max.y, max.z }, color);

		// 加速度の方向を示す線を中央から生やす（オプション）
		Vector3 center = {
			(min.x + max.x) * 0.5f,
			(min.y + max.y) * 0.5f,
			(min.z + max.z) * 0.5f
		};
		// 加速度の大きさに応じて線の長さを調整（必要に応じて倍率を調整してください）
		Vector3 accEnd = center + field.acceleration * 10.0f;
		Vector4 accColor = { 1.0f, 0.5f, 0.0f, 1.0f }; // オレンジ色
		drawer->DrawLine3d(center, accEnd, accColor);
	}

	void Particle2D::EmitParticle(const Vector3& position, const Vector3& velocity, const Vector2& scale, float rotation, float rotationSpeed, float lifeTime, const Vector4& color, EasingType easingType) {
		for (auto& p : particles_) {
			if (!p.isActive) {
				p.position = position;
				p.velocity = velocity;
				p.scale = scale;
				p.rotation = rotation;
				p.rotationSpeed = rotationSpeed;
				p.lifeTime = lifeTime;
				p.currentTime = 0.0f;
				p.color = color;
				p.easingType = easingType;
				p.isActive = true;
				break;
			}
		}
	}

	void Particle2D::Emit2D(const Vector2& position, const Vector2& velocity, const Vector2& scale, float lifeTime, const Vector4& color) {
		EmitParticle(
			{ position.x, position.y, 0.0f },
			{ velocity.x, velocity.y, 0.0f },
			scale, 0.0f, 0.0f, lifeTime, color
		);
	}

	void Particle2D::Emit3D(const Vector3& position, const Vector3& velocity, const Vector2& scale, float lifeTime, const Vector4& color) {
		EmitParticle(
			position, velocity, scale, 0.0f, 0.0f, lifeTime, color
		);
	}


	void Particle2D::UpdateEmitter(Emitter& emitter) {
		const float kDeltaTime = 1.0f / 60.0f;
		emitter.frequencyTime += kDeltaTime;

		// 設定した頻度（秒）を超えたら発生させる
		if (emitter.frequencyTime >= emitter.frequency) {
			emitter.frequencyTime -= emitter.frequency; // 時間をリセット（超過分は残す）

			// 指定範囲のランダムなfloatを返すラムダ式
			auto GetRandomFloat = [this](float minVal, float maxVal) {
				return minVal + distColor_(mt_) * (maxVal - minVal);
				};

			// 各種ベクトルのランダム補間用ラムダ式
			auto GetRandomVector3 = [&](const Vector3& minVec, const Vector3& maxVec) -> Vector3 {
				return {
					GetRandomFloat(minVec.x, maxVec.x),
					GetRandomFloat(minVec.y, maxVec.y),
					GetRandomFloat(minVec.z, maxVec.z)
				};
				};

			auto GetRandomVector2 = [&](const Vector2& minVec, const Vector2& maxVec) -> Vector2 {
				return {
					GetRandomFloat(minVec.x, maxVec.x),
					GetRandomFloat(minVec.y, maxVec.y)
				};
				};

			auto GetRandomVector4 = [&](const Vector4& minVec, const Vector4& maxVec) -> Vector4 {
				return {
					GetRandomFloat(minVec.x, maxVec.x),
					GetRandomFloat(minVec.y, maxVec.y),
					GetRandomFloat(minVec.z, maxVec.z),
					GetRandomFloat(minVec.w, maxVec.w)
				};
				};

			// 指定された個数分、エミッターの設定値に基づいて生成
			for (uint32_t i = 0; i < emitter.count; ++i) {
				Vector3 velocity = GetRandomVector3(emitter.minVelocity, emitter.maxVelocity);
				Vector2 scale = GetRandomVector2(emitter.minScale, emitter.maxScale);
				float rotation = GetRandomFloat(emitter.minRotation, emitter.maxRotation);
				float rotSpeed = GetRandomFloat(emitter.minRotationSpeed, emitter.maxRotationSpeed);
				float lifeTime = GetRandomFloat(emitter.minLifeTime, emitter.maxLifeTime);
				Vector4 color = GetRandomVector4(emitter.minColor, emitter.maxColor);

				// 共通関数を使ってパーティクルを1つ生成
				EmitParticle(
					emitter.position,
					velocity,
					scale,
					rotation,
					rotSpeed,
					lifeTime,
					color,
					emitter.easingType
				);
			}
		}
	}

	void Particle2D::Clear() {
		for (auto& p : particles_) {
			p.isActive = false;
		}
	}

	void Particle2D::SetColor(const EwanEngine::ObjectColor& objectColor) {
		if (!objectColor_) {
			objectColor_ = std::make_unique<ObjectColor>();
			objectColor_->Initialize();
		}
		objectColor_->SetColor(objectColor.GetColor());

		// マテリアルにも即座に反映させる場合
		if (materialData_) {
			materialData_->color = objectColor_->GetColor();
		}
	}

	void Particle2D::SetColor(const MyMath::Vector4& color) {
		if (!objectColor_) {
			objectColor_ = std::make_unique<ObjectColor>();
			objectColor_->Initialize();
		}
		objectColor_->SetColor(color);

		if (materialData_) {
			materialData_->color = color;
		}
	}

	void Particle2D::Update() {
		for (auto& p : particles_) {
			if (!p.isActive) {
				continue;
			}

			p.currentTime += 1.0f / 60.0f;
			if (p.currentTime >= p.lifeTime) {
				p.isActive = false;
				continue;
			}

			float t = p.currentTime / p.lifeTime;
			float alphaRate = CalculateEasing(t, p.easingType);
			p.color.w = 1.0f - alphaRate;

			p.position += p.velocity * (1.0f / 60.0f);
			p.rotation += p.rotationSpeed * (1.0f / 60.0f);
		}

		UpdateMaterialData();
	}

	void Particle2D::UpdateMaterialData() {
		if (materialData_ == nullptr) {
			return;
		}

		materialData_->uvTransform = MakeIdentity4x4();
	}

	MyMath::Matrix4x4 Particle2D::MakeWorldMatrix(const Particle& particle) const {
		Matrix4x4 scale = MakeScaleMatrix(Vector3(particle.scale.x, particle.scale.y, 1.0f));
		Matrix4x4 rotate = MakeRotateZMatrix(particle.rotation);
		Matrix4x4 translate = MakeTranslateMatrix(Vector3(particle.position.x, particle.position.y, 0.0f));
		return Multiply(scale, Multiply(rotate, translate));
	}

	MyMath::Matrix4x4 Particle2D::MakeWVP(const Particle& particle, const Camera& camera) const {

		// 1. スケール行列
		Matrix4x4 matScale = MakeScaleMatrix({ particle.scale.x, particle.scale.y, 1.0f });

		// 2. パーティクルのZ軸回転行列
		Matrix4x4 matRotate = MakeRotateZMatrix(particle.rotation);

		// 3. 平行移動行列
		Matrix4x4 matTranslate = MakeTranslateMatrix(particle.position);

		if (spaceMode_ == ParticleSpace::k3D_Billboard) {
			// ---  3Dビルボードモード ---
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

			// ワールド行列 = スケール * ビルボード回転 * 平行移動
			Matrix4x4 matWorld = Multiply(matScale, Multiply(matRotate, Multiply(matBillboard, matTranslate)));

			// WVP = World * View * Projection
			Matrix4x4 matWVP = Multiply(matWorld, Multiply(camera.matView, camera.matProjection));
			return matWVP;

		} else {
			// --- 2Dモード ---
			Matrix4x4 world = MakeWorldMatrix(particle);
			Matrix4x4 view = MakeIdentity4x4();
			Matrix4x4 projection = MakeOrthographicMatrix(0.0f, 0.0f, 1280.0f, 720.0f, 0.0f, 1.0f);
			return Multiply(world, Multiply(view, projection));
		}
	}

	void Particle2D::UpdateInstancingData(const Camera& camera) {
		uint32_t writeIndex = 0;

		for (const auto& p : particles_) {
			if (!p.isActive) {
				continue;
			}
			if (writeIndex >= maxInstanceCount_) {
				break;
			}

			instancingData_[writeIndex].WVP = MakeWVP(p, camera);
			instancingData_[writeIndex].color = p.color;
			++writeIndex;
		}

		// ⭕️ 後半のループで writeIndex が増える前に、アクティブな数を保存する！
		activeInstanceCount_ = writeIndex;

		for (; writeIndex < maxInstanceCount_; ++writeIndex) {
			instancingData_[writeIndex].WVP = MakeIdentity4x4();
			instancingData_[writeIndex].color = { 1.0f, 1.0f, 1.0f, 1.0f };
		}
	}

	float Particle2D::CalculateEasing(float t, EasingType type) {
		switch (type) {
		case EasingType::EaseIn:  return t * t;          // 2次関数で加速
		case EasingType::EaseOut: return 1.0f - (1.0f - t) * (1.0f - t); // 2次関数で減速
		case EasingType::Linear:  return t;
		default: return t;
		}
	}

	void Particle2D::Draw(const Camera& camera) {
		UpdateInstancingData(camera);

		if (activeInstanceCount_ == 0) {
			return;
		}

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

		commandList->DrawIndexedInstanced(indexCount_, activeInstanceCount_, 0, 0, 0);
	}
}
