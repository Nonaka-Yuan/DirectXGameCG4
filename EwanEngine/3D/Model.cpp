#include "Model.h"
#include "Graphics/TextureManager.h"
#include "Graphics/GraphicsPipeline.h"
#include "WorldTransform.h"
#include "3D/Camera.h"
#include "DirectionalLight.h"
#include "PointLight.h"
#include "SpotLight.h"
#include "ObjectColor.h"
#include "PrimitiveDrawer.h"
#include <fstream>
#include <sstream>
#include <cassert>
#include <cmath>
#include <cstring> 
#include <algorithm> 

using namespace MyMath;

namespace EwanEngine {
	DirectionalLight* Model::defaultDirectionalLight_ = nullptr;
	PointLight* Model::defaultPointLight_ = nullptr;
	std::unique_ptr<PointLight> Model::dummyPointLight_ = nullptr;
	SpotLight* Model::defaultSpotLight_ = nullptr;
	std::unique_ptr<SpotLight> Model::dummySpotLight_ = nullptr;

	Model::~Model() {
	}

	std::unique_ptr<Model> Model::CreateFromOBJ(const std::string& modelName) {
		std::unique_ptr<Model> model = std::make_unique<Model>();

		std::string directoryPath = "resources/" + modelName;
		std::string fileName = modelName + ".obj";

		model->Initialize(directoryPath, fileName);

		return model;
	}

	std::unique_ptr<Model> Model::CreateFromGLTF(const std::string& modelName) {
		std::unique_ptr<Model> model = std::make_unique<Model>();

		std::string directoryPath = "resources/" + modelName;
		std::string fileName = modelName + ".gltf";

		model->Initialize(directoryPath, fileName);

		return model;
	}

	Node Model::ReadNode(aiNode* node) {
		Node result;

		aiVector3D scale, translate;
		aiQuaternion rotate;
		node->mTransformation.Decompose(scale, rotate, translate); // assimpのSRT分解

		result.transform.scale = { scale.x, scale.y, scale.z };
		result.transform.rotate = { rotate.x, -rotate.y, -rotate.z, rotate.w }; // 右手->左手（Y軸反転+回転方向反転）
		result.transform.translate = { -translate.x, translate.y, translate.z };   // 右手->左手（X軸反転）

		result.localMatrix = MakeAffineMatrix(result.transform.scale, result.transform.rotate, result.transform.translate);

		result.name = node->mName.C_Str();
		result.children.resize(node->mNumChildren);
		for (uint32_t childIndex = 0; childIndex < node->mNumChildren; ++childIndex) {
			result.children[childIndex] = ReadNode(node->mChildren[childIndex]);
		}
		return result;
	}

	void Model::UpdateNodeRecursive(Node& node, const MyMath::Matrix4x4& parentMatrix) {
		Matrix4x4 localMatrix = node.localMatrix;

		if (hasAnimation_) {
			auto it = animation_.nodeAnimations.find(node.name);
			if (it != animation_.nodeAnimations.end()) {
				const NodeAnimation& nodeAnimation = it->second;

				Vector3 translate = Animatior::CalculateValue(nodeAnimation.translate.keyframes, animationTime_);
				Quaternion rotate = Animatior::CalculateValue(nodeAnimation.rotate.keyframes, animationTime_);
				Vector3 scale = Animatior::CalculateValue(nodeAnimation.scale.keyframes, animationTime_);

				Matrix4x4 matScale = MakeScaleMatrix(scale);
				Matrix4x4 matRotate = MakeRotateMatrix(rotate);
				Matrix4x4 matTranslate = MakeTranslateMatrix(translate);

				localMatrix = matScale * matRotate * matTranslate;
			}
		}

		node.worldMatrix = localMatrix * parentMatrix;

		for (auto& child : node.children) {
			UpdateNodeRecursive(child, node.worldMatrix);
		}
	}

	SkinCluster Model::CreateSkinCluster(const Skeleton& skeleton, const ModelData& modelData) {
		auto* dxCommon = DirectXCommon::GetInstance();
		SkinCluster skinCluster;
		// palette用のResourceを確保
		skinCluster.paletteResource = dxCommon->CreateBufferResource(sizeof(WellForGPU) * skeleton.joints.size());
		WellForGPU* mappedPalette = nullptr;
		skinCluster.paletteResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedPalette));
		skinCluster.mappedPalette = { mappedPalette, skeleton.joints.size() }; // spanを使ってアクセスするようになる

		uint32_t paletteSrvIndex = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferSRV(
			skinCluster.paletteResource.Get(),
			paletteSrvIndex,
			static_cast<UINT>(skeleton.joints.size()),
			sizeof(WellForGPU)
		);
		skinCluster.paletteSrvHandle.first = dxCommon->GetSrvCPUHandle(paletteSrvIndex);
		skinCluster.paletteSrvHandle.second = dxCommon->GetSrvGPUHandle(paletteSrvIndex);

		skinCluster.influenceResource = dxCommon->CreateBufferResource(sizeof(VertexInfluence) * modelData.vertices.size());
		VertexInfluence* mappedInfluence = nullptr;
		skinCluster.influenceResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedInfluence));
		std::memset(mappedInfluence, 0, sizeof(VertexInfluence) * modelData.vertices.size()); // 0埋め。weightを0にしておく
		skinCluster.mappedInfluence = { mappedInfluence, modelData.vertices.size() };

		// ---- influence用のVBVを作成 ----
		skinCluster.influenceBufferView.BufferLocation = skinCluster.influenceResource->GetGPUVirtualAddress();
		skinCluster.influenceBufferView.SizeInBytes = UINT(sizeof(VertexInfluence) * modelData.vertices.size());
		skinCluster.influenceBufferView.StrideInBytes = sizeof(VertexInfluence);

		// InverseBindPoseMatrixを格納する場所を作成して、単位行列で埋める
		skinCluster.inverseBindPoseMatrices.resize(skeleton.joints.size());
		std::generate(skinCluster.inverseBindPoseMatrices.begin(), skinCluster.inverseBindPoseMatrices.end(), MakeIdentity4x4);

		// ModelのSkinCluster情報を解析
		for (const auto& jointWeight : modelData.skinClusterData) {
			auto it = skeleton.jointMap.find(jointWeight.first); // jointWeight.firstはjoint名なので、skeletonに対象となるjointが含まれているか判断
			if (it == skeleton.jointMap.end()) {
				continue; // そんな名前のJointは存在しない。なので次に回す
			}

			// (*it).secondにjointのindexが入っているので、該当のindexのinverseBindPoseMatrixを代入
			skinCluster.inverseBindPoseMatrices[(*it).second] = jointWeight.second.inverseBindPoseMatrix;

			for (const auto& vertexWeight : jointWeight.second.vertexWeights) {
				auto& currentInfluence = skinCluster.mappedInfluence[vertexWeight.vertexIndex]; // 該当のvertexIndexのinfluence情報を参照しておく
				for (uint32_t index = 0; index < kNumMaxInfluence; ++index) { // 空いているところに入れる
					if (currentInfluence.weights[index] == 0.0f) { // weight==0が空いている状態なので、その場所にweightとjointのindexを代入
						currentInfluence.weights[index] = vertexWeight.weight;
						currentInfluence.jointIndices[index] = (*it).second;
						break;
					}
				}
			}
		}

		return skinCluster;
	}

	void Model::InitializeComputeSkinning() {
		auto* dxCommon = DirectXCommon::GetInstance();

		// ① 入力頂点バッファのSRV（既存のvertexResourceにもう1つ視点を追加するだけ）
		inputVertexSrvIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferSRV(vertexResource.Get(), inputVertexSrvIndex_, vertexCount, sizeof(VertexData));
		inputVertexSrvHandle_ = dxCommon->GetSrvGPUHandle(inputVertexSrvIndex_);

		// ② ウェイト・インデックス情報のSRV
		influenceSrvIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferSRV(skinCluster_.influenceResource.Get(), influenceSrvIndex_, vertexCount, sizeof(VertexInfluence));
		influenceSrvHandle_ = dxCommon->GetSrvGPUHandle(influenceSrvIndex_);

		// ③ 出力先（UAV）。中身はVertexDataと同じレイアウト
		outputVerticesResource_ = dxCommon->CreateUAVBufferResource(sizeof(VertexData) * vertexCount);
		outputUavIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferUAV(outputVerticesResource_.Get(), outputUavIndex_, vertexCount, sizeof(VertexData));

		outputVertexBufferView_.BufferLocation = outputVerticesResource_->GetGPUVirtualAddress();
		outputVertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount;
		outputVertexBufferView_.StrideInBytes = sizeof(VertexData);

		// ④ SkinningInformation（頂点数を渡すだけの小さなCB）
		skinningInfoResource_ = dxCommon->CreateBufferResource(sizeof(SkinningInformation));
		skinningInfoResource_->Map(0, nullptr, reinterpret_cast<void**>(&skinningInfoData_));
		skinningInfoData_->numVertices = vertexCount;
	}

	void Model::DispatchSkinning() {
		auto* commandList = DirectXCommon::GetInstance()->GetCommandList();
		auto* pipeline = GraphicsPipeline::GetInstance();

		// 前フレームの描画で頂点バッファ状態になっているので、UAVに戻す
		D3D12_RESOURCE_BARRIER toUAV{};
		toUAV.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toUAV.Transition.pResource = outputVerticesResource_.Get();
		toUAV.Transition.StateBefore = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
		toUAV.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		toUAV.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		commandList->ResourceBarrier(1, &toUAV);

		commandList->SetComputeRootSignature(pipeline->GetSkinningComputeRootSignature());
		commandList->SetPipelineState(pipeline->GetSkinningComputePipelineState());

		ID3D12DescriptorHeap* descriptorHeaps[] = { DirectXCommon::GetInstance()->GetSrvHeap() };
		commandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);

		commandList->SetComputeRootDescriptorTable(0, skinCluster_.paletteSrvHandle.second); // t0
		commandList->SetComputeRootDescriptorTable(1, inputVertexSrvHandle_);                 // t1
		commandList->SetComputeRootDescriptorTable(2, influenceSrvHandle_);                   // t2
		commandList->SetComputeRootDescriptorTable(3, DirectXCommon::GetInstance()->GetSrvGPUHandle(outputUavIndex_)); // u0
		commandList->SetComputeRootConstantBufferView(4, skinningInfoResource_->GetGPUVirtualAddress());

		uint32_t threadGroupCount = (vertexCount + 1023) / 1024;
		commandList->Dispatch(threadGroupCount, 1, 1);

		// UAV書き込み完了 → 頂点バッファとして読める状態に戻す
		D3D12_RESOURCE_BARRIER uavBarrier{};
		uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarrier.UAV.pResource = outputVerticesResource_.Get();
		commandList->ResourceBarrier(1, &uavBarrier);

		D3D12_RESOURCE_BARRIER toVBV{};
		toVBV.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toVBV.Transition.pResource = outputVerticesResource_.Get();
		toVBV.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		toVBV.Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
		toVBV.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		commandList->ResourceBarrier(1, &toVBV);
	}

	void Model::Initialize(const std::string& directoryPath, const std::string& filename) {

		DirectXCommon* dxCommon = DirectXCommon::GetInstance();

		ModelData modelData = LoadModelFile(directoryPath, filename);
		rootNode_ = modelData.rootNode;
		skeleton_ = CreateSkeleton(rootNode_);
		hasSkeleton_ = !modelData.skinClusterData.empty();

		if (hasSkeleton_) {
			skinCluster_ = CreateSkinCluster(skeleton_, modelData);
		}

		vertexCount = static_cast<UINT>(modelData.vertices.size());
		indexCount_ = static_cast<UINT>(modelData.indices.size());

		if (modelData.material.textureFilePath.empty()) {
			textureHandle_ = TextureManager::GetInstance()->Load("resources/white1x1.png");
		} else {
			textureHandle_ = TextureManager::GetInstance()->Load(modelData.material.textureFilePath);
		}

		vertexResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(VertexData) * vertexCount);

		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::memcpy(vertexData, modelData.vertices.data(), sizeof(VertexData) * vertexCount);

		if (hasSkeleton_) {
			InitializeComputeSkinning();
		}

		CreateIndexResource(modelData);

		materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));

		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));

		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->enableLighting = true;
		materialData->shininess = 32.0f;
		materialData->uvTransform = MyMath::MakeScaleMatrix(modelData.material.uvScale);
		materialData->environmentCoefficient = 0.0f;

		static uint32_t defaultEnvironmentTextureHandle = TextureManager::GetInstance()->Load("resources/rostock_laage_airport_4k.dds");
		environmentTextureHandle_ = defaultEnvironmentTextureHandle;

		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

	}

	std::unique_ptr<Model> Model::CreateSphere(uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load("resources/white1x1.png");
			model->InitializeSphere(defaultTextureHandle);
		} else {
			model->InitializeSphere(textureHandle);
		}

		return model;
	}

	void Model::InitializeSphere(uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		DirectXCommon* dxCommon = DirectXCommon::GetInstance();

		const uint32_t kSubdivision = 16;
		const float pi = 3.1415926535f;
		const float kLonEvery = 2.0f * pi / kSubdivision;
		const float kLatEvery = pi / kSubdivision;

		std::vector<VertexData> vertices;

		for (uint32_t latIndex = 0; latIndex < kSubdivision; ++latIndex) {
			float lat = -pi / 2.0f + kLatEvery * latIndex;
			for (uint32_t lonIndex = 0; lonIndex < kSubdivision; ++lonIndex) {
				uint32_t lonIndexNext = (lonIndex + 1) % kSubdivision;
				float lon = lonIndex * kLonEvery;
				float lonNext = lonIndexNext * kLonEvery;

				auto makeVertex = [&](float la, float lo) {
					VertexData v;
					v.position = { std::cos(la) * std::cos(lo), std::sin(la), std::cos(la) * std::sin(lo), 1.0f };
					v.normal = { v.position.x, v.position.y, v.position.z };
					v.texcoord = { lo / (2.0f * pi), 1.0f - (la + pi / 2.0f) / pi };
					return v;
					};

				VertexData v0 = makeVertex(lat, lon);
				VertexData v1 = makeVertex(lat + kLatEvery, lon);
				VertexData v2 = makeVertex(lat, lonNext);
				VertexData v3 = makeVertex(lat + kLatEvery, lonNext);

				vertices.push_back(v0); vertices.push_back(v1); vertices.push_back(v2);
				vertices.push_back(v1); vertices.push_back(v3); vertices.push_back(v2);
			}
		}

		vertexCount = static_cast<UINT>(vertices.size());

		vertexResource = dxCommon->CreateBufferResource(sizeof(VertexData) * vertexCount);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::memcpy(vertexData, vertices.data(), sizeof(VertexData) * vertexCount);
		vertexResource->Unmap(0, nullptr);

		materialResource = dxCommon->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->enableLighting = true;
		materialData->uvTransform = MyMath::MakeIdentity4x4();

		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

	}

	std::unique_ptr<Model> Model::CreateCloth(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load("resources/white1x1.png");
			model->InitializeCloth(size, div, defaultTextureHandle);
		} else {
			model->InitializeCloth(size, div, textureHandle);
		}
		return model;
	}

	void Model::InitializeCloth(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		clothDiv_ = div;
		isSimpleCape_ = false;

		clothPoints_.clear();
		clothConstraints_.clear();

		for (uint32_t y = 0; y <= div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothPoint p;
				p.pos = { (x / (float)div - 0.5f) * size.x, (0.5f - y / (float)div) * size.y, 0.0f };
				p.pre_pos = p.pos;
				p.weight = (y == 0) ? 0.0f : 1.0f;
				clothPoints_.push_back(p);
			}
		}

		auto AddConstraint = [&](int x, int y, int offsetX, int offsetY, ConstraintType type) {
			int targetX = x + offsetX;
			int targetY = y + offsetY;
			if (targetX >= 0 && targetX <= (int)div && targetY >= 0 && targetY <= (int)div) {
				ClothConstraint c;
				c.p1_index = y * (div + 1) + x;
				c.p2_index = targetY * (div + 1) + targetX;
				MyMath::Vector3 diff = clothPoints_[c.p1_index].pos - clothPoints_[c.p2_index].pos;
				c.rest_length = Length(diff);
				c.type = type;
				clothConstraints_.push_back(c);
			}
			};

		for (int y = 0; y <= (int)div; ++y) {
			for (int x = 0; x <= (int)div; ++x) {
				AddConstraint(x, y, -1, 0, ConstraintType::kStructural);
				AddConstraint(x, y, 0, -1, ConstraintType::kStructural);
				AddConstraint(x, y, -1, -1, ConstraintType::kShear);
				AddConstraint(x, y, 1, -1, ConstraintType::kShear);
				AddConstraint(x, y, -2, 0, ConstraintType::kBending);
				AddConstraint(x, y, 0, -2, ConstraintType::kBending);
			}
		}

		vertexCount = div * div * 6;
		vertexResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(VertexData) * vertexCount);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->enableLighting = true;
		materialData->shininess = 32.0f;
		materialData->uvTransform = MakeIdentity4x4();

		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		UpdateCloth(0.0f, { 0.0f, 0.0f, 0.0f });
	}

	// --- 簡易マントの生成と初期化 ---
	std::unique_ptr<Model> Model::CreateSimpleCape(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load("resources/white1x1.png");
			model->InitializeSimpleCape(size, div, defaultTextureHandle);
		} else {
			model->InitializeSimpleCape(size, div, textureHandle);
		}
		return model;
	}

	void Model::InitializeSimpleCape(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		clothDiv_ = div;
		isSimpleCape_ = true; // フラグをオン

		clothPoints_.clear();
		clothConstraints_.clear();

		// 1. 質点の生成（位置関係は従来のグリッドと同じ）
		for (uint32_t y = 0; y <= div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothPoint p;
				p.pos = { (x / (float)div - 0.5f) * size.x, (0.5f - y / (float)div) * size.y, 0.0f };
				p.pre_pos = p.pos;
				// 一番上の行 (y == 0) は固定（肩や首に固定）
				p.weight = (y == 0) ? 0.0f : 1.0f;
				clothPoints_.push_back(p);
			}
		}

		// 2. 制約（バネ）の生成：【縦方向のバネのみ】追加する
		for (uint32_t y = 0; y < div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothConstraint c;
				c.p1_index = y * (div + 1) + x;       // 上の点
				c.p2_index = (y + 1) * (div + 1) + x; // 下の点

				MyMath::Vector3 diff = clothPoints_[c.p1_index].pos - clothPoints_[c.p2_index].pos;
				c.rest_length = Length(diff);
				c.type = ConstraintType::kStructural; // 縦の構造維持のみ
				clothConstraints_.push_back(c);
			}
		}

		// 描画用リソース生成処理
		vertexCount = div * div * 6;
		vertexResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(VertexData) * vertexCount);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->enableLighting = true;
		materialData->shininess = 32.0f;
		materialData->uvTransform = MakeIdentity4x4();

		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		UpdateCloth(0.0f, { 0.0f, 0.0f, 0.0f });
	}

	void Model::UpdateCloth(float dt, const Vector3& gravity, const ClothWindField* windField, const std::function<void(MyMath::Vector3&)>& collisionResolver) {
		// シミュレーション方式に応じてdispatch
		if (clothParams_.simType == ClothSimType::kPBD) {
			UpdateClothPBD(dt, gravity, windField, collisionResolver);
			return;
		}

		if (dt > 0.0f) {
			clothTotalTime_ += dt;

			float subDt = dt / static_cast<float>(clothParams_.subSteps);

			for (int step = 0; step < clothParams_.subSteps; ++step) {
				for (uint32_t y = 0; y <= clothDiv_; ++y) {
					for (uint32_t x = 0; x <= clothDiv_; ++x) {
						int index = y * (clothDiv_ + 1) + x;
						auto& p = clothPoints_[index];

						if (p.weight == 0.0f) continue;

						Vector3 force = gravity;

						if (windField && windField->isActive) {
							if (p.pos.x >= windField->area.min.x && p.pos.x <= windField->area.max.x &&
								p.pos.y >= windField->area.min.y && p.pos.y <= windField->area.max.y &&
								p.pos.z >= windField->area.min.z && p.pos.z <= windField->area.max.z) {

								float dirLen = Length(windField->direction);
								if (dirLen > 0.001f) {
									Vector3 windDir = windField->direction / dirLen;

									Vector3 p_right = (x < clothDiv_) ? clothPoints_[index + 1].pos : p.pos;
									Vector3 p_left = (x > 0) ? clothPoints_[index - 1].pos : p.pos;
									Vector3 p_down = (y < clothDiv_) ? clothPoints_[index + (clothDiv_ + 1)].pos : p.pos;
									Vector3 p_up = (y > 0) ? clothPoints_[index - (clothDiv_ + 1)].pos : p.pos;

									Vector3 v_hor = p_right - p_left;
									Vector3 v_ver = p_up - p_down;
									Vector3 normal = { 0.0f, 0.0f, -1.0f };
									if (Length(v_hor) > 0.001f && Length(v_ver) > 0.001f) {
										normal = Normalize(Cross(v_hor, v_ver));
									}

									float noise = std::sin(clothTotalTime_ * windField->frequency + p.pos.x * 2.0f + p.pos.y * 2.0f);
									float currentStrength = windField->baseStrength + windField->gustiness * noise;

									float drag = std::abs(Dot(normal, windDir));

									Vector3 windForce = windDir * (currentStrength /** drag*/);
									force += windForce;
								}
							}
						}

						Vector3 v = (p.pos - p.pre_pos) * clothParams_.damping;
						p.pre_pos = p.pos;
						p.pos += v + force * (subDt * subDt);
					}
				}
				for (int i = 0; i < clothParams_.relaxationCount; ++i) {
					for (auto& c : clothConstraints_) {
						ClothPoint& p1 = clothPoints_[c.p1_index];
						ClothPoint& p2 = clothPoints_[c.p2_index];

						Vector3 diff = p2.pos - p1.pos;
						float dist = MyMath::Length(diff);
						if (dist == 0.0f) continue;

						float offset = dist - c.rest_length;
						Vector3 dir = diff / dist;

						float totalWeight = p1.weight + p2.weight;
						if (totalWeight == 0.0f) continue;

						bool isStretch = offset > 0.0f;
						float stiffness = 1.0f;

						switch (c.type) {
						case ConstraintType::kStructural:
							stiffness = isStretch ? clothParams_.structuralStretch : clothParams_.structuralCompress;
							break;
						case ConstraintType::kShear:
							stiffness = isStretch ? clothParams_.shearStretch : clothParams_.shearCompress;
							break;
						case ConstraintType::kBending:
							stiffness = isStretch ? clothParams_.bendingStretch : clothParams_.bendingCompress;
							break;
						}

						stiffness *= clothParams_.stiffnessBase;

						Vector3 correction = dir * (offset * stiffness);

						if (p1.weight > 0.0f) p1.pos += correction * (p1.weight / totalWeight);
						if (p2.weight > 0.0f) p2.pos -= correction * (p2.weight / totalWeight);
					}

					if (collisionResolver) {
						for (auto& p : clothPoints_) {
							if (p.weight == 0.0f) continue;
							collisionResolver(p.pos);
						}
					}
				}

				// --- 簡易マント(Simple Cape)モード時の横方向のブレンド処理 ---
				if (isSimpleCape_ && clothParams_.horizontalBlend > 0.0f) {
					for (uint32_t y = 1; y <= clothDiv_; ++y) {
						for (uint32_t x = 0; x <= clothDiv_; ++x) {
							int index = y * (clothDiv_ + 1) + x;
							if (clothPoints_[index].weight == 0.0f) continue;

							Vector3& currentPos = clothPoints_[index].pos;
							Vector3 neighborSum = { 0.0f, 0.0f, 0.0f };
							float count = 0.0f;

							// 左隣の点
							if (x > 0) {
								neighborSum += clothPoints_[index - 1].pos;
								count += 1.0f;
							}
							// 右隣の点
							if (x < clothDiv_) {
								neighborSum += clothPoints_[index + 1].pos;
								count += 1.0f;
							}

							if (count > 0.0f) {
								Vector3 targetPos = neighborSum / count;
								// 縦方向(Y)はバネに任せ、XZ方向のみ横隣りに寄せる
								currentPos.x = currentPos.x + (targetPos.x - currentPos.x) * clothParams_.horizontalBlend;
								currentPos.z = currentPos.z + (targetPos.z - currentPos.z) * clothParams_.horizontalBlend;
							}
						}
					}
				}
			}
		}

		VertexData* mapped = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&mapped));

		int index = 0;
		for (uint32_t y = 0; y < clothDiv_; ++y) {
			for (uint32_t x = 0; x < clothDiv_; ++x) {
				int i0 = y * (clothDiv_ + 1) + x;
				int i1 = y * (clothDiv_ + 1) + (x + 1);
				int i2 = (y + 1) * (clothDiv_ + 1) + x;
				int i3 = (y + 1) * (clothDiv_ + 1) + (x + 1);

				auto setVertex = [&](int mappedIdx, int pointIdx, float u, float v) {
					mapped[mappedIdx].position = { clothPoints_[pointIdx].pos.x, clothPoints_[pointIdx].pos.y, clothPoints_[pointIdx].pos.z, 1.0f };
					mapped[mappedIdx].texcoord = { u, v };
					};

				float u0 = x / (float)clothDiv_, v0 = y / (float)clothDiv_;
				float u1 = (x + 1) / (float)clothDiv_, v1 = y / (float)clothDiv_;
				float u2 = x / (float)clothDiv_, v2 = (y + 1) / (float)clothDiv_;
				float u3 = (x + 1) / (float)clothDiv_, v3 = (y + 1) / (float)clothDiv_;

				setVertex(index++, i0, u0, v0);
				setVertex(index++, i1, u1, v1);
				setVertex(index++, i2, u2, v2);

				setVertex(index++, i1, u1, v1);
				setVertex(index++, i3, u3, v3);
				setVertex(index++, i2, u2, v2);
			}
		}

		for (uint32_t i = 0; i < vertexCount; i += 3) {
			Vector3 v0 = { mapped[i].position.x, mapped[i].position.y, mapped[i].position.z };
			Vector3 v1 = { mapped[i + 1].position.x, mapped[i + 1].position.y, mapped[i + 1].position.z };
			Vector3 v2 = { mapped[i + 2].position.x, mapped[i + 2].position.y, mapped[i + 2].position.z };

			Vector3 normal = Normalize(Cross(v1 - v0, v2 - v0));

			mapped[i].normal = normal;
			mapped[i + 1].normal = normal;
			mapped[i + 2].normal = normal;
		}

		vertexResource->Unmap(0, nullptr);
	}

	/*void Model::Update(const WorldTransform& worldTransform, const Camera& camera) {
		if (hasAnimation_) {
			animationTime_ += 1.0f / 60.0f;
			animationTime_ = std::fmod(animationTime_, animation_.duration);
		}

		UpdateNodeRecursive(rootNode_, worldTransform.matWorld_);

		TransformationMatrix* transformData = nullptr;
		worldTransform.GetConstBuffer()->Map(0, nullptr, reinterpret_cast<void**>(&transformData));


		transformData->WVP = rootNode_.worldMatrix * camera.matView * camera.matProjection;
		transformData->World = rootNode_.worldMatrix;

		worldTransform.GetConstBuffer()->Unmap(0, nullptr);
	}*/

	void Model::Update(WorldTransform& worldTransform, const Camera& camera) {
		if (hasAnimation_) {
			animationTime_ += 1.0f / 60.0f;
			animationTime_ = std::fmod(animationTime_, animation_.duration);

			if (hasSkeleton_) {
				ApplyAnimation(skeleton_, animation_, animationTime_);
			}
		}

		if (hasSkeleton_) {
			EwanEngine::Update(skeleton_);
			EwanEngine::Update(skinCluster_, skeleton_);
			DispatchSkinning();
			worldTransform.TransferMatrix(worldTransform.matWorld_);
		} else {
			UpdateNodeRecursive(rootNode_, worldTransform.matWorld_);
			worldTransform.TransferMatrix(rootNode_.worldMatrix);
		}
	}

	void Model::PreDraw(BlendMode blendMode) {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kObject3d)
		);

		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kObject3d, blendMode)
		);

		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	void Model::PostDraw() {
	}

	void Model::Draw(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor) {
		Draw(worldTransform, camera, textureHandle_, objectColor);
	}

	void Model::Draw(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor) {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();

		/*PipelineType pipelineType;
		if (hasSkeleton_) {
			pipelineType = PipelineType::kSkinning;
		} else {
			pipelineType = clothPoints_.empty() ? PipelineType::kObject3d : PipelineType::kCloth3d;
		}*/

		PipelineType pipelineType = clothPoints_.empty() ? PipelineType::kObject3d : PipelineType::kCloth3d;

		commandList->SetGraphicsRootSignature(GraphicsPipeline::GetInstance()->GetRootSignature(pipelineType));
		commandList->SetPipelineState(GraphicsPipeline::GetInstance()->GetPipelineState(pipelineType, BlendMode::kNormal));

		if (!dummyPointLight_) {
			dummyPointLight_ = std::make_unique<PointLight>();
			dummyPointLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
			dummyPointLight_->data->intensity = 0.0f;
		}

		if (!dummySpotLight_) {
			dummySpotLight_ = std::make_unique<SpotLight>();
			dummySpotLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
			dummySpotLight_->data->active = 0;
		}

		/*if (hasSkeleton_) {
			D3D12_VERTEX_BUFFER_VIEW vbvs[2] = {
				vertexBufferView,
				skinCluster_.influenceBufferView
			};
			commandList->IASetVertexBuffers(0, 2, vbvs);
		} else {
			commandList->IASetVertexBuffers(0, 1, &vertexBufferView);
		}*/

		D3D12_VERTEX_BUFFER_VIEW vbv = hasSkeleton_ ? outputVertexBufferView_ : vertexBufferView;
		commandList->IASetVertexBuffers(0, 1, &vbv);

		commandList->IASetIndexBuffer(&indexBufferView_);

		commandList->SetGraphicsRootConstantBufferView(0, materialResource->GetGPUVirtualAddress());

		commandList->SetGraphicsRootConstantBufferView(1, worldTransform.GetConstBuffer()->GetGPUVirtualAddress());

		commandList->SetGraphicsRootDescriptorTable(2, TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle));

		DirectionalLight* lightToUse = directionalLight_ ? directionalLight_ : defaultDirectionalLight_;
		if (lightToUse) {
			commandList->SetGraphicsRootConstantBufferView(3, lightToUse->GetGPUVirtualAddress());
		}
		commandList->SetGraphicsRootConstantBufferView(4, camera.GetConstBuffer()->GetGPUVirtualAddress());

		ObjectColor* colorToUse = objectColor ? objectColor : defaultObjectColor_.get();
		commandList->SetGraphicsRootConstantBufferView(5, colorToUse->GetConstBuffer()->GetGPUVirtualAddress());

		PointLight* pointLight = pointLight_ ? pointLight_ : defaultPointLight_;
		if (!pointLight) {
			pointLight = dummyPointLight_.get();
		}
		commandList->SetGraphicsRootConstantBufferView(6, pointLight->GetGPUVirtualAddress());

		SpotLight* spotLightToUse = spotLight_ ? spotLight_ : defaultSpotLight_;
		if (!spotLightToUse) {
			spotLightToUse = dummySpotLight_.get();
		}
		commandList->SetGraphicsRootConstantBufferView(7, spotLightToUse->GetGPUVirtualAddress());

		// 環境マップ用SRV
		D3D12_GPU_DESCRIPTOR_HANDLE envHandle = TextureManager::GetInstance()->GetSrvHandleGPU(environmentTextureHandle_);

		//if (hasSkeleton_) {
		//	// kSkinning: 8番=MatrixPalette, 9番=環境マップ
		//	commandList->SetGraphicsRootDescriptorTable(8, skinCluster_.paletteSrvHandle.second);
		//	commandList->SetGraphicsRootDescriptorTable(9, envHandle);
		//} else {
		//	// kObject3d / kCloth3d: 8番=環境マップ
		//	commandList->SetGraphicsRootDescriptorTable(8, envHandle);
		//}

		commandList->SetGraphicsRootDescriptorTable(8, envHandle);

		if (indexCount_ > 0) {
			commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
		} else {
			commandList->DrawInstanced(vertexCount, 1, 0, 0);

		}
	}

	void Model::SetColor(const MyMath::Vector4& color) {
		if (!defaultObjectColor_) {
			defaultObjectColor_ = std::make_unique<ObjectColor>();
			defaultObjectColor_->Initialize();
		}
		defaultObjectColor_->SetColor(color);
	}

	void Model::SetShininess(float shininess) {
		if (materialData) {
			materialData->shininess = shininess;
		}
	}

	void Model::SetEnvironmentCoefficient(float coefficient) {
		if (materialData) {
			materialData->environmentCoefficient = coefficient;
		}
	}

	void Model::Finalize() {
		dummyPointLight_.reset();
		dummySpotLight_.reset();
	}

	void Model::Cleanup() {
		skinCluster_.Finalize();
	}


	// ============================================================
	// PBD (Position-Based Dynamics) 実装
	// Verletとの違い：明示的な速度でムーブ → 位置制約射影 → 射影後の位置差分から速度を再計算
	// pre_pos はここでは「制約射影前の予測位置」として使用（Verletの「前フレーム位置」とは別物）
	// ============================================================
	void Model::UpdateClothPBD(float dt, const Vector3& gravity, const ClothWindField* windField,
		const std::function<void(Vector3&)>& collisionResolver) {

		if (dt > 0.0f) {
			clothTotalTime_ += dt;
			float subDt = dt / static_cast<float>(clothParams_.subSteps);

			for (int step = 0; step < clothParams_.subSteps; ++step) {

				// ---- Step 1: 外力を速度に加算 → 速度を減衰 → 予測位置を計算 ----
				for (uint32_t y = 0; y <= clothDiv_; ++y) {
					for (uint32_t x = 0; x <= clothDiv_; ++x) {
						int index = y * (clothDiv_ + 1) + x;
						auto& p = clothPoints_[index];
						if (p.weight == 0.0f) continue;

						Vector3 force = gravity;

						// 風力計算（UpdateClothのVerlet版と同一ロジック）
						if (windField && windField->isActive) {
							if (p.pos.x >= windField->area.min.x && p.pos.x <= windField->area.max.x &&
								p.pos.y >= windField->area.min.y && p.pos.y <= windField->area.max.y &&
								p.pos.z >= windField->area.min.z && p.pos.z <= windField->area.max.z) {

								float dirLen = Length(windField->direction);
								if (dirLen > 0.001f) {
									Vector3 windDir = windField->direction / dirLen;

									Vector3 p_right = (x < clothDiv_) ? clothPoints_[index + 1].pos : p.pos;
									Vector3 p_left = (x > 0) ? clothPoints_[index - 1].pos : p.pos;
									Vector3 p_down = (y < clothDiv_) ? clothPoints_[index + (clothDiv_ + 1)].pos : p.pos;
									Vector3 p_up = (y > 0) ? clothPoints_[index - (clothDiv_ + 1)].pos : p.pos;

									Vector3 v_hor = p_right - p_left;
									Vector3 v_ver = p_up - p_down;
									Vector3 normal = { 0.0f, 0.0f, -1.0f };
									if (Length(v_hor) > 0.001f && Length(v_ver) > 0.001f) {
										normal = Normalize(Cross(v_hor, v_ver));
									}

									float noise = std::sin(clothTotalTime_ * windField->frequency + p.pos.x * 2.0f + p.pos.y * 2.0f);
									float currentStrength = windField->baseStrength + windField->gustiness * noise;
									float drag = std::abs(Dot(normal, windDir));
									force += windDir * (currentStrength * drag);
								}
							}
						}

						// 速度を更新して減衰（Verletの damping は (pos-pre_pos) に乗算するが
						// PBDでは速度に直接乗算。同じパラメータで近似的に同じ減衰感になる）
						p.velocity += force * subDt;
						p.velocity = p.velocity * clothParams_.damping;

						// 予測位置を計算。制約射影後に速度を更新するため射影前の位置をpre_posに保存
						p.pre_pos = p.pos;
						p.pos += p.velocity * subDt;
					}
				}

				// ---- Step 2: 距離制約を反復的に射影（Verletと同一ロジック） ----
				for (int i = 0; i < clothParams_.relaxationCount; ++i) {
					for (auto& c : clothConstraints_) {
						ClothPoint& p1 = clothPoints_[c.p1_index];
						ClothPoint& p2 = clothPoints_[c.p2_index];

						Vector3 diff = p2.pos - p1.pos;
						float dist = MyMath::Length(diff);
						if (dist == 0.0f) continue;

						float offset = dist - c.rest_length;
						Vector3 dir = diff / dist;

						float totalWeight = p1.weight + p2.weight;
						if (totalWeight == 0.0f) continue;

						bool isStretch = offset > 0.0f;
						float stiffness = 1.0f;
						switch (c.type) {
						case ConstraintType::kStructural:
							stiffness = isStretch ? clothParams_.structuralStretch : clothParams_.structuralCompress; break;
						case ConstraintType::kShear:
							stiffness = isStretch ? clothParams_.shearStretch : clothParams_.shearCompress; break;
						case ConstraintType::kBending:
							stiffness = isStretch ? clothParams_.bendingStretch : clothParams_.bendingCompress; break;
						}
						stiffness *= clothParams_.stiffnessBase;

						Vector3 correction = dir * (offset * stiffness);
						if (p1.weight > 0.0f) p1.pos += correction * (p1.weight / totalWeight);
						if (p2.weight > 0.0f) p2.pos -= correction * (p2.weight / totalWeight);
					}

					if (collisionResolver) {
						for (auto& p : clothPoints_) {
							if (p.weight == 0.0f) continue;
							collisionResolver(p.pos);
						}
					}
				}

				// ---- Step 3: 制約射影後の位置変化から速度を再計算（PBDの核心）----
				// Verletは制約射影後も pos-pre_pos が暗黙の速度になるが、
				// PBDでは明示的に再計算することでダンピング制御が分離できる
				for (auto& p : clothPoints_) {
					if (p.weight == 0.0f) continue;
					p.velocity = (p.pos - p.pre_pos) / subDt;
				}

				// ---- 簡易マントモードの横方向ブレンド（Verletと同一） ----
				if (isSimpleCape_ && clothParams_.horizontalBlend > 0.0f) {
					for (uint32_t y = 1; y <= clothDiv_; ++y) {
						for (uint32_t x = 0; x <= clothDiv_; ++x) {
							int index = y * (clothDiv_ + 1) + x;
							if (clothPoints_[index].weight == 0.0f) continue;

							Vector3& currentPos = clothPoints_[index].pos;
							Vector3 neighborSum = { 0.0f, 0.0f, 0.0f };
							float count = 0.0f;

							if (x > 0) { neighborSum += clothPoints_[index - 1].pos; count += 1.0f; }
							if (x < clothDiv_) { neighborSum += clothPoints_[index + 1].pos; count += 1.0f; }

							if (count > 0.0f) {
								Vector3 targetPos = neighborSum / count;
								currentPos.x += (targetPos.x - currentPos.x) * clothParams_.horizontalBlend;
								currentPos.z += (targetPos.z - currentPos.z) * clothParams_.horizontalBlend;
							}
						}
					}
				}
			}
		}

		// ---- 頂点バッファの更新（UpdateClothのVerlet版と同一） ----
		VertexData* mapped = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&mapped));

		int index = 0;
		for (uint32_t y = 0; y < clothDiv_; ++y) {
			for (uint32_t x = 0; x < clothDiv_; ++x) {
				int i0 = y * (clothDiv_ + 1) + x;
				int i1 = y * (clothDiv_ + 1) + (x + 1);
				int i2 = (y + 1) * (clothDiv_ + 1) + x;
				int i3 = (y + 1) * (clothDiv_ + 1) + (x + 1);

				auto setVertex = [&](int mappedIdx, int pointIdx, float u, float v) {
					mapped[mappedIdx].position = { clothPoints_[pointIdx].pos.x, clothPoints_[pointIdx].pos.y, clothPoints_[pointIdx].pos.z, 1.0f };
					mapped[mappedIdx].texcoord = { u, v };
					};

				float u0 = x / (float)clothDiv_, v0 = y / (float)clothDiv_;
				float u1 = (x + 1) / (float)clothDiv_, v1 = y / (float)clothDiv_;
				float u2 = x / (float)clothDiv_, v2 = (y + 1) / (float)clothDiv_;
				float u3 = (x + 1) / (float)clothDiv_, v3 = (y + 1) / (float)clothDiv_;

				setVertex(index++, i0, u0, v0); setVertex(index++, i1, u1, v1); setVertex(index++, i2, u2, v2);
				setVertex(index++, i1, u1, v1); setVertex(index++, i3, u3, v3); setVertex(index++, i2, u2, v2);
			}
		}

		for (uint32_t i = 0; i < vertexCount; i += 3) {
			Vector3 v0 = { mapped[i].position.x, mapped[i].position.y, mapped[i].position.z };
			Vector3 v1 = { mapped[i + 1].position.x, mapped[i + 1].position.y, mapped[i + 1].position.z };
			Vector3 v2 = { mapped[i + 2].position.x, mapped[i + 2].position.y, mapped[i + 2].position.z };

			Vector3 normal = Normalize(Cross(v1 - v0, v2 - v0));
			mapped[i].normal = normal;
			mapped[i + 1].normal = normal;
			mapped[i + 2].normal = normal;
		}

		vertexResource->Unmap(0, nullptr);
	}

	void Model::DrawWireframe(const WorldTransform& worldTransform, bool drawStructural, bool drawShear, bool drawBending) {
		auto primitiveDrawer = PrimitiveDrawer::GetInstance();

		auto TransformPosition = [](const MyMath::Vector3& v, const MyMath::Matrix4x4& m) {
			MyMath::Vector3 result;
			result.x = v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0];
			result.y = v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1];
			result.z = v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2];
			return result;
			};

		for (const auto& c : clothConstraints_) {
			MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
			bool shouldDraw = false;

			if (c.type == ConstraintType::kStructural && drawStructural) {
				color = { 1.0f, 1.0f, 1.0f, 1.0f };
				shouldDraw = true;
			} else if (c.type == ConstraintType::kShear && drawShear) {
				color = { 1.0f, 1.0f, 0.0f, 1.0f };
				shouldDraw = true;
			} else if (c.type == ConstraintType::kBending && drawBending) {
				color = { 0.0f, 1.0f, 1.0f, 1.0f };
				shouldDraw = true;
			}

			if (shouldDraw) {
				MyMath::Vector3 p1_world = TransformPosition(clothPoints_[c.p1_index].pos, worldTransform.matWorld_);
				MyMath::Vector3 p2_world = TransformPosition(clothPoints_[c.p2_index].pos, worldTransform.matWorld_);

				primitiveDrawer->DrawLine3d(p1_world, p2_world, color);
			}
		}
	}

	void Model::PlayAnimation(const std::string& directoryPath, const std::string& filename) {
		Animatior animatior;
		animation_ = animatior.LoadAnimationFile(directoryPath, filename);
		animationTime_ = 0.0f;
		hasAnimation_ = true;
	}

	void Model::DrawSkeleton(const WorldTransform& worldTransform) const {
		if (!hasSkeleton_) {
			return;
		}

		auto* drawer = PrimitiveDrawer::GetInstance();

		for (const Joint& joint : skeleton_.joints) {
			Matrix4x4 jointWorldMatrix = joint.skeletonSpaceMatrix * worldTransform.matWorld_;
			Vector3 jointPos = {
				jointWorldMatrix.m[3][0],
				jointWorldMatrix.m[3][1],
				jointWorldMatrix.m[3][2]
			};

			// ジョイント位置に小さな球
			drawer->DrawSphere(jointPos, 0.05f, { 1.0f, 1.0f, 0.0f, 1.0f }); // 黄色

			// 親ジョイントとの間に線を引く
			if (joint.parent) {
				Matrix4x4 parentWorldMatrix = skeleton_.joints[*joint.parent].skeletonSpaceMatrix * worldTransform.matWorld_;
				Vector3 parentPos = {
					parentWorldMatrix.m[3][0],
					parentWorldMatrix.m[3][1],
					parentWorldMatrix.m[3][2]
				};
				drawer->DrawLine3d(parentPos, jointPos, { 0.0f, 1.0f, 0.0f, 1.0f }); // 緑色
			}
		}
	}

	void Model::CreateIndexResource(const ModelData& modelData) {
		auto* dxCommon = DirectXCommon::GetInstance();

		indexResource_ = dxCommon->CreateBufferResource(sizeof(uint32_t) * modelData.indices.size());

		indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
		indexBufferView_.SizeInBytes = sizeof(uint32_t) * static_cast<UINT>(modelData.indices.size());
		indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* mappedIndex = nullptr;
		indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedIndex));
		std::memcpy(mappedIndex, modelData.indices.data(), sizeof(uint32_t) * modelData.indices.size());
		indexResource_->Unmap(0, nullptr);
	}

	ModelData Model::LoadModelFile(const std::string& directoryPath, const std::string& filename) {
		ModelData modelData;

		Assimp::Importer importer;
		std::string filePath = directoryPath + "/" + filename;

		const aiScene* scene = importer.ReadFile(filePath.c_str(),
			aiProcess_FlipWindingOrder | aiProcess_FlipUVs | aiProcess_Triangulate);

		OutputDebugStringA(("Loading: " + filePath + "\n").c_str());
		// さらにエラー詳細も出す
		if (!scene) {
			OutputDebugStringA(importer.GetErrorString());
			OutputDebugStringA("\n");
		}

		assert(scene && scene->HasMeshes());

		OutputDebugStringA(("Opening file: " + filePath + "\n").c_str());

		for (uint32_t meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
			aiMesh* mesh = scene->mMeshes[meshIndex];
			assert(mesh->HasNormals());
			assert(mesh->HasTextureCoords(0));
			modelData.vertices.resize(mesh->mNumVertices);

			for (uint32_t vertexIndex = 0; vertexIndex < mesh->mNumVertices; ++vertexIndex) {
				aiVector3D& position = mesh->mVertices[vertexIndex];
				aiVector3D& normal = mesh->mNormals[vertexIndex];
				aiVector3D& texcoord = mesh->mTextureCoords[0][vertexIndex];
				modelData.vertices[vertexIndex].position = { -position.x, position.y, position.z, 1.0f };
				modelData.vertices[vertexIndex].normal = { -normal.x, normal.y, normal.z };
				modelData.vertices[vertexIndex].texcoord = { texcoord.x, texcoord.y };
			}

			for (uint32_t faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
				aiFace& face = mesh->mFaces[faceIndex];
				assert(face.mNumIndices == 3);

				for (uint32_t element = 0; element < face.mNumIndices; ++element) {
					uint32_t vertexIndex = face.mIndices[element];
					modelData.indices.push_back(vertexIndex);
				}
			}

			for (uint32_t boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex) {
				aiBone* bone = mesh->mBones[boneIndex];
				std::string jointName = bone->mName.C_Str();
				JointWeightData& jointWeightData = modelData.skinClusterData[jointName];

				aiMatrix4x4 bindPoseMatrixAssimp = bone->mOffsetMatrix.Inverse();
				aiVector3D scale,translate;
				aiQuaternion rotation;
				bindPoseMatrixAssimp.Decompose(scale, rotation, translate);
				Matrix4x4 bindPoseMatrix = MakeAffineMatrix({scale.x,scale.y,scale.z},{rotation.x,-rotation.y,-rotation.z,rotation.w}, {-translate.x,translate.y,translate.z});
				jointWeightData.inverseBindPoseMatrix = Inverse(bindPoseMatrix);

				for (uint32_t weightIndex = 0; weightIndex < bone->mNumWeights; ++weightIndex) {
					jointWeightData.vertexWeights.push_back({bone->mWeights[weightIndex].mWeight,bone->mWeights[weightIndex].mVertexId});
				}
			}
		}

		for (uint32_t materialIndex = 0; materialIndex < scene->mNumMaterials; ++materialIndex) {
			aiMaterial* material = scene->mMaterials[materialIndex];
			if (material->GetTextureCount(aiTextureType_DIFFUSE) > 0) {
				aiString texturePath;
				material->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath);
				modelData.material.textureFilePath = directoryPath + "/" + texturePath.C_Str();
			}
		}

		modelData.rootNode = ReadNode(scene->mRootNode);

		return modelData;
	}

	MaterialData Model::LoadMaterialTemplateFile(const std::string& directoryPath, const std::string& filename) {
		MaterialData materialData;
		std::string line;
		std::ifstream file(directoryPath + "/" + filename);
		assert(file.is_open());

		while (std::getline(file, line)) {
			std::string identifier;
			std::istringstream s(line);
			s >> identifier;

			if (identifier == "map_Kd") {
				std::string token;
				std::vector<std::string> tokens;

				while (s >> token) {
					tokens.push_back(token);
				}

				if (!tokens.empty()) {
					materialData.textureFilePath = directoryPath + "/" + tokens.back();

					if (tokens.size() > 3) {
						for (size_t i = 0; i <= tokens.size() - 4; ++i) {
							if (tokens[i] == "-s") {
								materialData.uvScale.x = std::stof(tokens[i + 1]);
								materialData.uvScale.y = std::stof(tokens[i + 2]);
								materialData.uvScale.z = std::stof(tokens[i + 3]);
								break;
							}
						}
					}
				}
			}
		}

		return materialData;
	}

}