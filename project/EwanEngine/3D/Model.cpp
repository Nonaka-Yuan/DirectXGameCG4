#include "Model.h"
#include "Base/FrameTimer.h"
#include "ModelResource.h"
#include "Base/AssetPath.h"
#include "Graphics/TextureManager.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/ComputePipeline.h"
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
#include <numbers>
#include <unordered_map>

using namespace MyMath;

namespace EwanEngine {
	DirectionalLight* Model::defaultDirectionalLight_ = nullptr;
	PointLight* Model::defaultPointLight_ = nullptr;
	std::unique_ptr<PointLight> Model::dummyPointLight_ = nullptr;
	SpotLight* Model::defaultSpotLight_ = nullptr;
	std::unique_ptr<SpotLight> Model::dummySpotLight_ = nullptr;

	std::string DefaultEnvironmentMapPath() {
		return EngineAsset("resources/skybox/sky_city.dds");
	}

	namespace {
		/// <summary>パス → 解析済みのモデル。キーは作業ディレクトリからの相対パスなので、ゲームを替えたら必ず空にする</summary>
		std::unordered_map<std::string, ModelData>& ModelDataCache() {
			static std::unordered_map<std::string, ModelData> cache;
			return cache;
		}
	}

	void Model::ClearGameCaches() {
		// どれもキーが "resources/..." の相対パスです。**残すと、次のゲームの同じ名前のファイルに前のゲームの中身が返ります**
		ModelDataCache().clear();
		ModelResource::Finalize();
		Animatior::Finalize();

		// ライトの実体はゲームが持っていたもの。消えた後も指したままにしない
		defaultDirectionalLight_ = nullptr;
		defaultPointLight_ = nullptr;
		defaultSpotLight_ = nullptr;
	}

	Model::~Model() {
		auto* dxCommon = DirectXCommon::GetInstance();
		if (!dxCommon) {
			return;
		}

		// この機体専用に確保したSRV枠を返す。共有部（入力頂点・ウェイト）は ModelResource が返します。
		// これを忘れると、敵を沸かせ続けたときに128枠のヒープが一方通行で埋まります
		if (hasSkeleton_) {
			dxCommon->FreeSrvIndex(paletteSrvIndex_);
			dxCommon->FreeSrvIndex(outputUavIndex_);
		}
	}

	std::unique_ptr<Model> Model::CreateFromOBJ(const std::string& modelName) {
		// 1. メモリを確保
		std::unique_ptr<Model> model = std::make_unique<Model>();

		std::string directoryPath = "resources/" + modelName;
		std::string fileName = modelName + ".obj";

		// 2. 初期化
		model->Initialize(directoryPath, fileName);

		return model;
	}

	std::unique_ptr<Model> Model::CreateFromFile(const std::string& directoryPath, const std::string& filename) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		model->Initialize(directoryPath, filename);
		return model;
	}

	std::unique_ptr<Model> Model::CreateFromGLTF(const std::string& modelName) {
		// 1. メモリを確保
		std::unique_ptr<Model> model = std::make_unique<Model>();

		std::string directoryPath = "resources/" + modelName;

		// .gltfが無ければ.glbを探す（バイナリ形式でも同じ関数で読めるようにする）
		std::string fileName = modelName + ".gltf";
		std::ifstream gltfCheck(directoryPath + "/" + fileName);
		if (!gltfCheck.is_open()) {
			fileName = modelName + ".glb";
		}

		// 2. 初期化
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

		// アニメーションが有効な場合、現在の時間に応じたキーフレーム補間計算を行う
		if (hasAnimation_) {
			auto it = animation_->nodeAnimations.find(node.name);
			if (it != animation_->nodeAnimations.end()) {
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

		// 子ノードへ再帰的に行列を伝播
		for (auto& child : node.children) {
			UpdateNodeRecursive(child, node.worldMatrix);
		}
	}

	SkinCluster Model::CreateInstanceSkinCluster() {
		assert(resource_ && resource_->hasSkeleton);

		auto* dxCommon = DirectXCommon::GetInstance();
		SkinCluster skinCluster;

		const size_t jointCount = skeleton_.joints.size();

		// 1. palette用のResourceを確保。ここだけは体ごとに違う姿勢が入るので共有できない
		skinCluster.paletteResource = dxCommon->CreateBufferResource(sizeof(WellForGPU) * jointCount);
		WellForGPU* mappedPalette = nullptr;
		skinCluster.paletteResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedPalette));
		skinCluster.mappedPalette = { mappedPalette, jointCount }; // spanを使ってアクセスするようになる

		// パレット用SRVビューの生成
		paletteSrvIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferSRV(
			skinCluster.paletteResource.Get(),
			paletteSrvIndex_,
			static_cast<UINT>(jointCount),
			sizeof(WellForGPU)
		);
		skinCluster.paletteSrvHandle.first = dxCommon->GetSrvCPUHandle(paletteSrvIndex_);
		skinCluster.paletteSrvHandle.second = dxCommon->GetSrvGPUHandle(paletteSrvIndex_);

		// 2. 逆バインド行列はジョイント数ぶんの小さな配列なので複製で済ませる。
		//    頂点ウェイトのバッファは resource_ が持ったままで、ここには持ち込まない
		skinCluster.inverseBindPoseMatrices = resource_->inverseBindPoseMatrices;

		return skinCluster;
	}

	void Model::InitializeComputeSkinning() {
		auto* dxCommon = DirectXCommon::GetInstance();

		// ①② 入力（バインドポーズ頂点・ウェイト）のSRVは ModelResource が1組だけ作って共有する。
		//     ここで体数ぶん作ると、敵を増やしたときにSRVヒープを一番食うのがこの2つになる

		// ③ 出力先（UAV）。中身はVertexDataと同じレイアウト。
		//    スキニング結果は体ごとに違うので、これだけは個別に確保する
		// UAV のバッファは COMMON で作られる（前の状態は GpuResource が覚える）
		outputVerticesResource_.Attach(dxCommon->CreateUAVBufferResource(sizeof(VertexData) * vertexCount), D3D12_RESOURCE_STATE_COMMON);
		outputUavIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferUAV(outputVerticesResource_.Get(), outputUavIndex_, vertexCount, sizeof(VertexData));

		outputVertexBufferView_.BufferLocation = outputVerticesResource_.Get()->GetGPUVirtualAddress();
		outputVertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount;
		outputVertexBufferView_.StrideInBytes = sizeof(VertexData);

		// ④ SkinningInformation（頂点数を渡すだけの小さなCB）
		skinningInfoResource_ = dxCommon->CreateBufferResource(sizeof(SkinningInformation));
		skinningInfoResource_->Map(0, nullptr, reinterpret_cast<void**>(&skinningInfoData_));
		skinningInfoData_->numVertices = vertexCount;
	}

	void Model::DispatchSkinning() {
		auto* commandList = DirectXCommon::GetInstance()->GetCommandList();

		// 書き込み先（UAV）にする。前の状態（初回は COMMON、2回目からは頂点バッファ）は覚えてある
		TransitionNow(commandList, outputVerticesResource_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		// パイプラインステートの設定
		commandList->SetComputeRootSignature(ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kSkinning));
		commandList->SetPipelineState(ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kSkinning));

		ID3D12DescriptorHeap* descriptorHeaps[] = { DirectXCommon::GetInstance()->GetSrvHeap() };
		commandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);

		// リソースのバインド。t1/t2 は共有リソース側のSRVをそのまま指す
		commandList->SetComputeRootDescriptorTable(0, skinCluster_.paletteSrvHandle.second); // t0
		commandList->SetComputeRootDescriptorTable(1, resource_->inputVertexSrvHandle);       // t1
		commandList->SetComputeRootDescriptorTable(2, resource_->influenceSrvHandle);         // t2
		commandList->SetComputeRootDescriptorTable(3, DirectXCommon::GetInstance()->GetSrvGPUHandle(outputUavIndex_)); // u0
		commandList->SetComputeRootConstantBufferView(4, skinningInfoResource_->GetGPUVirtualAddress());

		// スキニング用のスレッドグループ数を計算してディパッチを実行
		uint32_t threadGroupCount = (vertexCount + 1023) / 1024;
		commandList->Dispatch(threadGroupCount, 1, 1);

		// UAV書き込み完了 → 頂点バッファとして読める状態に戻す（1回のバリアにまとめて出す）
		BarrierBatch barriers;
		barriers.Uav(outputVerticesResource_);
		barriers.Transition(outputVerticesResource_, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
		barriers.Flush(commandList);
	}

	void Model::Initialize(const std::string& directoryPath, const std::string& filename) {

		DirectXCommon* dxCommon = DirectXCommon::GetInstance();

		// --- 共有部の取得 ---
		// 同じファイルから作る2体目以降は、パースも頂点バッファ確保もSRV確保も一切走らない
		std::string resourceKey = directoryPath + "/" + filename;
		resource_ = ModelResource::Find(resourceKey);
		if (!resource_) {
			resource_ = ModelResource::Build(resourceKey, LoadModelFile(directoryPath, filename));
		}

		// --- ここから下はインスタンス固有 ---

		// 初期姿勢を複製して自分のポーズにする。ここを共有すると全員が同じ動きになる
		rootNode_ = resource_->bindPoseRoot;
		skeleton_ = resource_->bindPoseSkeleton;
		hasSkeleton_ = resource_->hasSkeleton;

		vertexCount = resource_->vertexCount;
		indexCount_ = resource_->indexCount;
		textureHandle_ = resource_->textureHandle;

		// 頂点・インデックスの実体は共有リソース側。ここにはビューだけを写す
		vertexBufferView = resource_->vertexBufferView;
		indexBufferView_ = resource_->indexBufferView;

		// スキニング初期設定
		if (hasSkeleton_) {
			skinCluster_ = CreateInstanceSkinCluster();
			InitializeComputeSkinning();
		}

		// マテリアルバッファの初期化。機体ごとに色やUVを変えられるよう個別に持つ
		materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));

		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
		materialData->shininess = 32.0f;
		uvScale_ = resource_->baseUvScale; // 既存のOBJマテリアルのuvScaleを初期値として引き継ぐ
		UpdateUVTransform();
		materialData->environmentCoefficient = 0.0f;

		// デフォルト環境マップテクスチャのロード
		static uint32_t defaultEnvironmentTextureHandle = TextureManager::GetInstance()->Load(DefaultEnvironmentMapPath());
		environmentTextureHandle_ = defaultEnvironmentTextureHandle;

		// デフォルトカラーの初期化
		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		// ★追加：マルチメッシュ・マルチマテリアル対応（メッシュが複数ある場合のみサブメッシュを構築）
		// 形状とテクスチャは共有リソースから借り、マテリアル定数バッファだけ個別に確保する
		if (resource_->subMeshes.size() > 1) {
			subMeshes_.reserve(resource_->subMeshes.size());
			for (const auto& info : resource_->subMeshes) {
				SubMesh subMesh;
				subMesh.name = info.name;
				subMesh.indexOffset = info.indexOffset;
				subMesh.indexCount = info.indexCount;
				subMesh.textureHandle = info.textureHandle;

				// サブメッシュ専用マテリアル定数バッファ
				subMesh.materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));
				subMesh.materialResource->Map(0, nullptr, reinterpret_cast<void**>(&subMesh.materialData));
				subMesh.materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
				subMesh.materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
				subMesh.materialData->shininess = 32.0f;
				subMesh.uvScale = info.uvScale; // 既存マテリアルのuvScaleを初期値として引き継ぐ
				subMesh.materialData->uvTransform = MyMath::MakeAffineMatrix(subMesh.uvScale, subMesh.uvRotate, subMesh.uvTranslate);
				subMesh.materialData->environmentCoefficient = 0.0f;

				subMeshes_.push_back(std::move(subMesh));
			}
		}
	}

	std::unique_ptr<Model> Model::CreateSphere(uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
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
		const float pi = std::numbers::pi_v<float>;
		const float kLonEvery = 2.0f * pi / kSubdivision;
		const float kLatEvery = pi / kSubdivision;

		std::vector<VertexData> vertices;

		// 緯度・経度からポリゴン頂点データを自動生成する
		for (uint32_t latIndex = 0; latIndex < kSubdivision; ++latIndex) {
			float lat = -pi / 2.0f + kLatEvery * latIndex;
			for (uint32_t lonIndex = 0; lonIndex < kSubdivision; ++lonIndex) {
				uint32_t lonIndexNext = (lonIndex + 1) % kSubdivision; // 位置(座標)用：巻き戻しでOK
				float lon = lonIndex * kLonEvery;
				float lonNext = lonIndexNext * kLonEvery;

				// UV用のu座標は巻き戻さず、常に単調増加させる
				float u0 = static_cast<float>(lonIndex) / kSubdivision;
				float u1 = static_cast<float>(lonIndex + 1) / kSubdivision; // 最後の区画でも 1.0 になる

				auto makeVertex = [&](float la, float lo, float u) {
					VertexData v;
					v.position = { std::cos(la) * std::cos(lo), std::sin(la), std::cos(la) * std::sin(lo), 1.0f };
					v.normal = { v.position.x, v.position.y, v.position.z };
					v.texcoord = { u, 1.0f - (la + pi / 2.0f) / pi };
					return v;
					};

				VertexData v0 = makeVertex(lat, lon, u0);
				VertexData v1 = makeVertex(lat + kLatEvery, lon, u0);
				VertexData v2 = makeVertex(lat, lonNext, u1);
				VertexData v3 = makeVertex(lat + kLatEvery, lonNext, u1);

				vertices.push_back(v0); vertices.push_back(v1); vertices.push_back(v2);
				vertices.push_back(v1); vertices.push_back(v3); vertices.push_back(v2);
			}
		}

		vertexCount = static_cast<UINT>(vertices.size());

		// 頂点バッファの割り当て
		vertexResource = dxCommon->CreateBufferResource(sizeof(VertexData) * vertexCount);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::memcpy(vertexData, vertices.data(), sizeof(VertexData) * vertexCount);
		vertexResource->Unmap(0, nullptr);

		// マテリアルの割り当て
		materialResource = dxCommon->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
		UpdateUVTransform();
		materialData->environmentCoefficient = 0.0f;

		static uint32_t defaultEnvironmentTextureHandle =
			TextureManager::GetInstance()->Load(DefaultEnvironmentMapPath());
		environmentTextureHandle_ = defaultEnvironmentTextureHandle;


		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();
	}

	std::unique_ptr<Model> Model::CreateCloth(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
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

		// 1. 各質点の初期グリッド配置（一番上の行は重み0.0で完全固定）
		for (uint32_t y = 0; y <= div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothPoint p;
				p.pos = { (x / (float)div - 0.5f) * size.x, (0.5f - y / (float)div) * size.y, 0.0f };
				p.pre_pos = p.pos;
				p.weight = (y == 0) ? 0.0f : 1.0f;
				clothPoints_.push_back(p);
			}
		}

		// 2. 制約（バネ）を接続するラムダ関数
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

		// 3. 構成バネ、せん断バネ、曲げバネをグリッド全体に網羅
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

		// 4. リソース生成とマテリアルの初期化
		vertexCount = div * div * 6;
		vertexResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(VertexData) * vertexCount);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
		materialData->shininess = 32.0f;
		UpdateUVTransform();
		static uint32_t defaultEnvironmentTextureHandle =
			TextureManager::GetInstance()->Load(DefaultEnvironmentMapPath());
		environmentTextureHandle_ = defaultEnvironmentTextureHandle;
		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		// 初回頂点ビルド
		UpdateCloth(0.0f, { 0.0f, 0.0f, 0.0f });
	}

	std::unique_ptr<Model> Model::CreateSimpleCape(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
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
		materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
		materialData->shininess = 32.0f;
		UpdateUVTransform();

		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		UpdateCloth(0.0f, { 0.0f, 0.0f, 0.0f });
	}

	void Model::UpdateCloth(float dt, const Vector3& gravity, const ClothWindField* windField, const std::function<void(MyMath::Vector3&)>& collisionResolver) {
		// PBD方式が指定されている場合はそちらへ分岐
		if (clothParams_.simType == ClothSimType::kPBD) {
			UpdateClothPBD(dt, gravity, windField, collisionResolver);
			return;
		}

		// --- 速度ベルレ（Verlet質量バネ）方式の実装 ---
		if (dt > 0.0f) {
			clothTotalTime_ += dt;

			float subDt = dt / static_cast<float>(clothParams_.subSteps);

			for (int step = 0; step < clothParams_.subSteps; ++step) {
				// 外力（重力・風力）と空気抵抗による位置更新
				for (uint32_t y = 0; y <= clothDiv_; ++y) {
					for (uint32_t x = 0; x <= clothDiv_; ++x) {
						int index = y * (clothDiv_ + 1) + x;
						auto& p = clothPoints_[index];

						if (p.weight == 0.0f) continue;

						Vector3 force = gravity;

						// 風力計算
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

						// ベルレ積分
						Vector3 v = (p.pos - p.pre_pos) * clothParams_.damping;
						p.pre_pos = p.pos;
						p.pos += v + force * (subDt * subDt);
					}
				}

				// リラクゼーション（バネ制約の反復補正演算）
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

					// 外部コリジョン解決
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

							// 左右の隣接ノードへXZ軸のみブレンドして形状の広がりを制御
							Vector3& currentPos = clothPoints_[index].pos;
							Vector3 neighborSum = { 0.0f, 0.0f, 0.0f };
							float count = 0.0f;

							if (x > 0) {
								neighborSum += clothPoints_[index - 1].pos;
								count += 1.0f;
							}
							if (x < clothDiv_) {
								neighborSum += clothPoints_[index + 1].pos;
								count += 1.0f;
							}

							if (count > 0.0f) {
								Vector3 targetPos = neighborSum / count;
								currentPos.x = currentPos.x + (targetPos.x - currentPos.x) * clothParams_.horizontalBlend;
								currentPos.z = currentPos.z + (targetPos.z - currentPos.z) * clothParams_.horizontalBlend;
							}
						}
					}
				}
			}
		}

		// 計算された質点座標から描画用の三角形頂点バッファを再構築する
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

		// 面法線の自動再計算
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

	void Model::Update(WorldTransform& worldTransform, const Camera& camera) {
		// アニメーション時間の進行。再生時刻は体ごとに独立しているので、
		// 同じクリップを共有していても各機体は別々のポーズになる
		if (hasAnimation_) {
			animationTime_ += animationSpeed_ * kFixedDeltaTime; // 再生位置は見た目だけなので秒。60 は直書きせず FrameTimer の定数から

			if (playback_ == AnimationPlayback::Loop) {
				// duration が0のクリップで0除算にならないよう保険をかける
				if (animation_->duration > 0.0f) {
					animationTime_ = std::fmod(animationTime_, animation_->duration);
				} else {
					animationTime_ = 0.0f;
				}
			} else if (animationTime_ >= animation_->duration) {
				// 末尾で止めて最後の姿勢を保持する。
				// 硬直や起き上がりのモーションが勝手に頭へ戻らないようにするため
				animationTime_ = animation_->duration;
				isAnimationFinished_ = true;
			}

			if (hasSkeleton_) {
				ApplyAnimation(skeleton_, *animation_, animationTime_);

				// 上半身レイヤー: 指定した部分木だけを別クリップで上書きする
				UpdateAnimationLayer();

				// 最後に上半身の追従などの追加回転を掛ける。
				// 毎フレーム上書きされる前提なので、ここで掛ける限り回転は累積しない
				ApplyJointAdditiveRotations();
			}
		}

		// スケルトンの有無によってワールド行列の適用方法やスキニングの実行を分ける
		if (hasSkeleton_) {
			EwanEngine::Update(skeleton_);
			EwanEngine::Update(skinCluster_, skeleton_);
			DispatchSkinning(); // GPUスキニングのコンピュートシェーダを実行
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
		// 空でOK
	}

	void Model::Draw(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor) {
		Draw(worldTransform, camera, textureHandle_, objectColor);
	}

	PipelineType Model::GetPipelineType() const {
		// 布か通常の3Dオブジェクトかでパイプラインを分ける
		return clothPoints_.empty() ? PipelineType::kObject3d : PipelineType::kCloth3d;
	}

	void Model::BindPipeline() const {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();
		const PipelineType pipelineType = GetPipelineType();
		commandList->SetGraphicsRootSignature(GraphicsPipeline::GetInstance()->GetRootSignature(pipelineType));
		// ブレンドはモデルごとに持つ。PreDraw の引数はここで上書きされるので届かない（SetBlendMode 参照）
		commandList->SetPipelineState(GraphicsPipeline::GetInstance()->GetPipelineState(pipelineType, blendMode_));
	}

	void Model::Draw(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor) {
		BindPipeline();
		DrawBound(worldTransform, camera, textureHandle, objectColor);
	}

	void Model::DrawBound(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor) {
		DrawBound(worldTransform, camera, textureHandle_, objectColor);
	}

	void Model::DrawBound(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor) {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();

		// ダミー用静的ライトオブジェクトの初期生成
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


		// スキニング有効時はCompute Skinningの出力バッファを、それ以外は標準の頂点バッファをセット
		D3D12_VERTEX_BUFFER_VIEW vbv = hasSkeleton_ ? outputVertexBufferView_ : vertexBufferView;
		commandList->IASetVertexBuffers(0, 1, &vbv);
		commandList->IASetIndexBuffer(&indexBufferView_);

		// ★共通の定数バッファ（Transform/Light/Camera/ObjectColor/環境マップ）は
		//   サブメッシュ間で共有するので、ループの外で1回だけセットする
		commandList->SetGraphicsRootConstantBufferView(1, worldTransform.GetConstBuffer()->GetGPUVirtualAddress());

		// 平行光源の適用
		DirectionalLight* lightToUse = directionalLight_ ? directionalLight_ : defaultDirectionalLight_;
		if (lightToUse) {
			commandList->SetGraphicsRootConstantBufferView(3, lightToUse->GetGPUVirtualAddress());
		}
		commandList->SetGraphicsRootConstantBufferView(4, camera.GetConstBuffer()->GetGPUVirtualAddress());

		// オブジェクトカラーの適用
		ObjectColor* colorToUse = objectColor ? objectColor : defaultObjectColor_.get();
		commandList->SetGraphicsRootConstantBufferView(5, colorToUse->GetConstBuffer()->GetGPUVirtualAddress());

		// 点光源の適用
		PointLight* pointLight = pointLight_ ? pointLight_ : defaultPointLight_;
		if (!pointLight) pointLight = dummyPointLight_.get();
		commandList->SetGraphicsRootConstantBufferView(6, pointLight->GetGPUVirtualAddress());

		// スポットライトの適用
		SpotLight* spotLightToUse = spotLight_ ? spotLight_ : defaultSpotLight_;
		if (!spotLightToUse) spotLightToUse = dummySpotLight_.get();
		commandList->SetGraphicsRootConstantBufferView(7, spotLightToUse->GetGPUVirtualAddress());

		D3D12_GPU_DESCRIPTOR_HANDLE envHandle = TextureManager::GetInstance()->GetSrvHandleGPU(environmentTextureHandle_);
		commandList->SetGraphicsRootDescriptorTable(8, envHandle);

		if (!subMeshes_.empty()) {
			// マルチメッシュ・マルチマテリアル：サブメッシュごとにマテリアル/テクスチャを切り替えて描画
			// 呼び出し側が明示的に別テクスチャを渡した場合（textureHandle != textureHandle_）は全サブメッシュに強制適用
			bool overrideTexture = (textureHandle != textureHandle_);
			for (const auto& subMesh : subMeshes_) {
				// 非表示のサブメッシュは飛ばす（武器の持ち替えなど）
				if (!subMesh.visible) {
					continue;
				}
				commandList->SetGraphicsRootConstantBufferView(0, subMesh.materialResource->GetGPUVirtualAddress());
				uint32_t texToUse = overrideTexture ? textureHandle : subMesh.textureHandle;
				commandList->SetGraphicsRootDescriptorTable(2, TextureManager::GetInstance()->GetSrvHandleGPU(texToUse));
				commandList->DrawIndexedInstanced(subMesh.indexCount, 1, subMesh.indexOffset, 0, 0);
			}
		} else {
			// 従来通り：単一メッシュ・単一マテリアル
			commandList->SetGraphicsRootConstantBufferView(0, materialResource->GetGPUVirtualAddress());
			commandList->SetGraphicsRootDescriptorTable(2, TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle));

			if (indexCount_ > 0) {
				commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
			} else {
				commandList->DrawInstanced(vertexCount, 1, 0, 0);
			}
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

	void Model::SetLightingMode(LightingMode mode) {
		if (materialData) {
			materialData->lightingMode = static_cast<int32_t>(mode);
		}
	}

	void Model::SetEnvironmentCoefficient(float coefficient) {
		if (materialData) {
			materialData->environmentCoefficient = coefficient;
		}
	}

	const std::string& Model::GetSubMeshName(size_t index) const {
	static const std::string kEmpty;
	return (index < subMeshes_.size()) ? subMeshes_[index].name : kEmpty;
}

int Model::FindSubMeshIndex(const std::string& name) const {
	for (size_t i = 0; i < subMeshes_.size(); ++i) {
		if (subMeshes_[i].name == name) {
			return static_cast<int>(i);
		}
	}

	// glTFは1つのオブジェクトがマテリアルの数だけ分割され、名前に "-0" "-1" が付く。
	// 呼ぶ側にその事情を押し付けたくないので、"Rifle" で "Rifle-0" も拾えるようにする
	const std::string prefix = name + "-";
	for (size_t i = 0; i < subMeshes_.size(); ++i) {
		if (subMeshes_[i].name.compare(0, prefix.size(), prefix) == 0) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

void Model::SetSubMeshVisible(size_t index, bool visible) {
	if (index < subMeshes_.size()) {
		subMeshes_[index].visible = visible;
	}
}

bool Model::IsSubMeshVisible(size_t index) const {
	return (index < subMeshes_.size()) && subMeshes_[index].visible;
}

bool Model::SetSubMeshVisible(const std::string& name, bool visible) {
	// 1つのオブジェクトがマテリアルの数だけ分割されるので、該当する全部に効かせる。
	// 1つ目だけ消すと、武器の一部が宙に浮いたまま残る
	const std::string prefix = name + "-";
	bool found = false;

	for (SubMesh& subMesh : subMeshes_) {
		if (subMesh.name == name || subMesh.name.compare(0, prefix.size(), prefix) == 0) {
			subMesh.visible = visible;
			found = true;
		}
	}

	if (!found) {
		// 名前の付け間違いは黙って無視されると原因が分からないので残しておく
		OutputDebugStringA(("[Model] sub-mesh not found: " + name + "\n").c_str());
	}
	return found;
}

void Model::ShowAllSubMeshes() {
	for (SubMesh& subMesh : subMeshes_) {
		subMesh.visible = true;
	}
}

void Model::SetSubMeshTexture(size_t index, uint32_t textureHandle) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].textureHandle = textureHandle;
		}
	}

	void Model::SetSubMeshShininess(size_t index, float shininess) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			subMeshes_[index].materialData->shininess = shininess;
		}
	}

	void Model::SetSubMeshLightingMode(size_t index, LightingMode mode) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			subMeshes_[index].materialData->lightingMode = static_cast<int32_t>(mode);
		}
	}

	void Model::SetSubMeshColor(size_t index, const MyMath::Vector4& color) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			subMeshes_[index].materialData->color = color;
		}
	}

	void Model::SetSubMeshUVTranslate(size_t index, const MyMath::Vector3& translate) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].uvTranslate = translate;
			UpdateSubMeshUVTransform(index);
		}
	}

	void Model::SetSubMeshUVScale(size_t index, const MyMath::Vector3& scale) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].uvScale = scale;
			UpdateSubMeshUVTransform(index);
		}
	}

	void Model::SetSubMeshUVRotate(size_t index, const MyMath::Vector3& rotate) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].uvRotate = rotate;
			UpdateSubMeshUVTransform(index);
		}
	}

	void Model::UpdateSubMeshUVTransform(size_t index) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			SubMesh& subMesh = subMeshes_[index];
			subMesh.materialData->uvTransform = MyMath::MakeAffineMatrix(subMesh.uvScale, subMesh.uvRotate, subMesh.uvTranslate);
		}
	}

	void Model::Finalize() {
		dummyPointLight_.reset();
		dummySpotLight_.reset();

		// 共有リソースとアニメーションのキャッシュも畳む。
		// Model の実体は既に全て破棄されている前提なので、参照が残ることはない
		ModelResource::Finalize();
		Animatior::Finalize();
	}

	void Model::UpdateUVTransform() {
		if (materialData) {
			materialData->uvTransform = MyMath::MakeAffineMatrix(uvScale_, uvRotate_, uvTranslate_);
		}
	}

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

						// 風力計算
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

						// 速度に直接外力を乗算
						p.velocity += force * subDt;
						p.velocity = p.velocity * clothParams_.damping;

						// 予測位置を計算。制約射影前に位置をpre_posに退避
						p.pre_pos = p.pos;
						p.pos += p.velocity * subDt;
					}
				}

				// ---- Step 2: 距離制約を反復的に射影 ----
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
				for (auto& p : clothPoints_) {
					if (p.weight == 0.0f) continue;
					p.velocity = (p.pos - p.pre_pos) / subDt;
				}

				// ---- 簡易マントモードの横方向ブレンド ----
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

		// ---- 頂点バッファの更新 ----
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

		// ローカル座標をワールド座標へ変換するラムダ関数
		auto TransformPosition = [](const MyMath::Vector3& v, const MyMath::Matrix4x4& m) {
			MyMath::Vector3 result;
			result.x = v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0];
			result.y = v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1];
			result.z = v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2];
			return result;
			};

		// 制約の種類（Structural / Shear / Bending）に応じて色を切り替えてデバッグ線を描画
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

	void Model::PlayAnimation(const std::string& directoryPath, const std::string& filename,
		const std::string& clipName, AnimationPlayback playback) {

		// 状態を見て毎フレーム呼ばれる前提なので、同じものが要求されたら何もしない。
		// ここで弾かないと animationTime_ が毎フレーム0に戻り、先頭の姿勢で固まる
		std::string key = directoryPath + "/" + filename + "#" + clipName;
		if (hasAnimation_ && key == currentClipKey_ && playback == playback_) {
			return;
		}

		// キー列は全個体で同じなので、キャッシュ内の実体を参照するだけにする。
		// 体数ぶんパースもコピーもしない
		const Animation* animation = Animatior::Acquire(directoryPath, filename, clipName);
		if (!animation) {
			return; // クリップが無い。今流しているものをそのまま続ける
		}

		animation_ = animation;
		currentClipKey_ = std::move(key);
		playback_ = playback;
		animationTime_ = 0.0f;
		isAnimationFinished_ = false;
		hasAnimation_ = true;
	}



	void Model::PlayAnimationOnLayer(const std::string& directoryPath, const std::string& filename,
		const std::string& clipName, const std::string& rootJointName, AnimationPlayback playback) {

		// 状態を見て毎フレーム呼ばれる前提。同じ要求なら何もしない
		std::string key = directoryPath + "/" + filename + "#" + clipName + "@" + rootJointName;
		if (upperLayer_.animation && key == upperLayer_.clipKey && playback == upperLayer_.playback) {
			return;
		}

		const Animation* animation = Animatior::Acquire(directoryPath, filename, clipName);
		if (!animation) {
			return; // クリップが無い。今重ねているものをそのまま続ける
		}

		upperLayer_.animation = animation;
		upperLayer_.clipKey = std::move(key);
		upperLayer_.rootJoint = rootJointName;
		upperLayer_.playback = playback;
		upperLayer_.time = 0.0f;
		upperLayer_.finished = false;
	}

	void Model::StopAnimationLayer() {
		upperLayer_ = AnimationLayer{};
	}

	void Model::UpdateAnimationLayer() {
		if (!upperLayer_.animation) {
			return;
		}

		// 進め方は下のクリップと同じ規則。時刻だけ別に持っている
		upperLayer_.time += layerAnimationSpeed_ * kFixedDeltaTime;
		if (upperLayer_.playback == AnimationPlayback::Loop) {
			if (upperLayer_.animation->duration > 0.0f) {
				upperLayer_.time = std::fmod(upperLayer_.time, upperLayer_.animation->duration);
			} else {
				upperLayer_.time = 0.0f;
			}
		} else if (upperLayer_.time >= upperLayer_.animation->duration) {
			upperLayer_.time = upperLayer_.animation->duration;
			upperLayer_.finished = true;
		}

		ApplyAnimationSubtree(skeleton_, *upperLayer_.animation, upperLayer_.time, upperLayer_.rootJoint);
	}

	void Model::SetJointAdditiveRotation(const std::string& jointName, const Quaternion& rotation) {
		jointAdditiveRotations_[jointName] = rotation;
	}


	bool Model::TryGetJointMatrix(const std::string& jointName, Matrix4x4& out) const {
		if (!hasSkeleton_) {
			return false;
		}

		auto found = skeleton_.jointMap.find(jointName);
		if (found == skeleton_.jointMap.end()) {
			return false;
		}

		out = skeleton_.joints[found->second].skeletonSpaceMatrix;
		return true;
	}

	void Model::ClearJointAdditiveRotations() {
		jointAdditiveRotations_.clear();
	}

	void Model::ApplyJointAdditiveRotations() {
		for (const auto& entry : jointAdditiveRotations_) {
			auto found = skeleton_.jointMap.find(entry.first);
			if (found == skeleton_.jointMap.end()) {
				continue; // そのボーンを持たないモデル。黙って無視する
			}

			// 親空間で掛ける。順番を逆にするとボーン自身のローカル軸まわりの回転になり、
			// 背骨のように向きの揃っていないボーンでは腕や頭が予想外の方向へ流れる
			Joint& joint = skeleton_.joints[found->second];
			joint.transform.rotate = entry.second * joint.transform.rotate;
		}
	}

	void Model::RestartAnimation() {
		animationTime_ = 0.0f;
		isAnimationFinished_ = false;
	}

	void Model::DrawSkeleton(const WorldTransform& worldTransform) const {
		if (!hasSkeleton_) {
			return;
		}

		auto* drawer = PrimitiveDrawer::GetInstance();

		// 全ジョイントの骨組み構造を走査して線・球を描画
		for (const Joint& joint : skeleton_.joints) {
			Matrix4x4 jointWorldMatrix = joint.skeletonSpaceMatrix * worldTransform.matWorld_;
			Vector3 jointPos = {
				jointWorldMatrix.m[3][0],
				jointWorldMatrix.m[3][1],
				jointWorldMatrix.m[3][2]
			};

			// ジョイント位置に小さな球（黄色）
			drawer->DrawSphere(jointPos, 0.05f, { 1.0f, 1.0f, 0.0f, 1.0f });

			// 親ジョイントとの間にボーン接続線（緑色）を引く
			if (joint.parent) {
				Matrix4x4 parentWorldMatrix = skeleton_.joints[*joint.parent].skeletonSpaceMatrix * worldTransform.matWorld_;
				Vector3 parentPos = {
					parentWorldMatrix.m[3][0],
					parentWorldMatrix.m[3][1],
					parentWorldMatrix.m[3][2]
				};
				drawer->DrawLine3d(parentPos, jointPos, { 0.0f, 1.0f, 0.0f, 1.0f });
			}
		}
	}

	const ModelData& Model::LoadModelFile(const std::string& directoryPath, const std::string& filename) {
		// 同じファイルを何度もパースしないためのキャッシュ。
		// assimp のパースはロード時間を支配するので、一度だけ読んで使い回す。
		// GPUバッファ側の共有は ModelResource が担当する。
		auto& modelDataCache = ModelDataCache();

		std::string filePath = directoryPath + "/" + filename;

		auto cached = modelDataCache.find(filePath);
		if (cached != modelDataCache.end()) {
			return cached->second;
		}

		ModelData modelData;

		Assimp::Importer importer;

		// 巻き込み順反転・UV反転・三角形化をアタッチしてReadFileを実行
		const aiScene* scene = importer.ReadFile(filePath.c_str(),
			aiProcess_FlipWindingOrder | aiProcess_FlipUVs | aiProcess_Triangulate);

		OutputDebugStringA(("Loading: " + filePath + "\n").c_str());
		if (!scene) {
			OutputDebugStringA(importer.GetErrorString());
			OutputDebugStringA("\n");
		}

		assert(scene && scene->HasMeshes());

		OutputDebugStringA(("Opening file: " + filePath + "\n").c_str());

		// メッシュデータのパース
		for (uint32_t meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
			aiMesh* mesh = scene->mMeshes[meshIndex];
			bool hasUV = mesh->HasTextureCoords(0);
			bool hasNormal = mesh->HasNormals();

			if (!hasUV) {
				OutputDebugStringA(("WARNING: mesh has no UV coordinates: " + std::string(mesh->mName.C_Str()) + "\n").c_str());
			}
			if (!hasNormal) {
				OutputDebugStringA(("WARNING: mesh has no normals: " + std::string(mesh->mName.C_Str()) + "\n").c_str());
			}

			// このメッシュの頂点・インデックスが、連結後バッファのどこから始まるか記録
			uint32_t vertexOffset = static_cast<uint32_t>(modelData.vertices.size());
			uint32_t indexOffset = static_cast<uint32_t>(modelData.indices.size());

			// 頂点情報を「push_back」で連結（★resize上書きバグの修正）
			for (uint32_t vertexIndex = 0; vertexIndex < mesh->mNumVertices; ++vertexIndex) {
				aiVector3D& position = mesh->mVertices[vertexIndex];

				ModelData::VertexData v;
				v.position = { -position.x, position.y, position.z, 1.0f };

				// 変更：法線がなければ上向き(0,1,0)などのデフォルト値
				if (hasNormal) {
					aiVector3D& normal = mesh->mNormals[vertexIndex];
					v.normal = { -normal.x, normal.y, normal.z };
				} else {
					v.normal = { 0.0f, 1.0f, 0.0f };
				}

				// ★変更：UVがなければ(0,0)埋め
				if (hasUV) {
					aiVector3D& texcoord = mesh->mTextureCoords[0][vertexIndex];
					v.texcoord = { texcoord.x, texcoord.y };
				} else {
					v.texcoord = { 0.0f, 0.0f };
				}

				modelData.vertices.push_back(v);
			}

			// インデックス情報を連結（頂点オフセットを加算してグローバルインデックス化）
			for (uint32_t faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
				aiFace& face = mesh->mFaces[faceIndex];
				assert(face.mNumIndices == 3);
				for (uint32_t element = 0; element < face.mNumIndices; ++element) {
					modelData.indices.push_back(vertexOffset + face.mIndices[element]);
				}
			}

			// このメッシュのサブメッシュ情報（描画範囲）を登録
			SubMeshData subMeshData;
			subMeshData.name = mesh->mName.C_Str();
			subMeshData.indexOffset = indexOffset;
			subMeshData.indexCount = static_cast<uint32_t>(modelData.indices.size()) - indexOffset;

			// ★このメッシュが参照するマテリアルのテクスチャを個別に取得（最後の1つで上書きしない）
			if (mesh->mMaterialIndex < scene->mNumMaterials) {
				aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];
				if (material->GetTextureCount(aiTextureType_DIFFUSE) > 0) {
					aiString texturePath;
					material->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath);

					// .glbの場合、テクスチャはファイルではなくシーン内に埋め込まれている("*0"のような参照になる)
					const aiTexture* embedded = scene->GetEmbeddedTexture(texturePath.C_Str());
					if (embedded) {
						if (embedded->mHeight == 0) {
							// mHeight==0は圧縮済み(PNG/JPG等)を意味し、mWidthがバイト数になる
							const uint8_t* raw = reinterpret_cast<const uint8_t*>(embedded->pcData);
							subMeshData.material.embeddedTexture.assign(raw, raw + embedded->mWidth);
							// 他モデルとキャッシュが衝突しないよう、ファイルパス込みのキーにする
							subMeshData.material.textureFilePath = filePath + texturePath.C_Str();
						} else {
							OutputDebugStringA("WARNING: uncompressed embedded texture is not supported.\n");
						}
					} else {
						subMeshData.material.textureFilePath = directoryPath + "/" + texturePath.C_Str();
					}
				}

				std::string mtlFileName = filename;
				size_t dotPos = mtlFileName.find_last_of('.');
				if (dotPos != std::string::npos) {
					mtlFileName = mtlFileName.substr(0, dotPos) + ".mtl";
					std::ifstream mtlCheck(directoryPath + "/" + mtlFileName);
					if (mtlCheck.is_open()) {
						mtlCheck.close();
						MaterialData mtlData = LoadMaterialTemplateFile(directoryPath, mtlFileName);
						if (mtlData.uvScale.x != 0.0f) { // パース成功していたら反映
							subMeshData.material.uvScale = mtlData.uvScale;
						}
					}
				}
			}
			modelData.subMeshes.push_back(subMeshData);

			// ボーン・スキンウェイト情報の抽出（頂点オフセットを加算してグローバル化）
			for (uint32_t boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex) {
				aiBone* bone = mesh->mBones[boneIndex];
				std::string jointName = bone->mName.C_Str();
				JointWeightData& jointWeightData = modelData.skinClusterData[jointName];

				aiMatrix4x4 bindPoseMatrixAssimp = bone->mOffsetMatrix.Inverse();
				aiVector3D scale, translate;
				aiQuaternion rotation;
				bindPoseMatrixAssimp.Decompose(scale, rotation, translate);
				Matrix4x4 bindPoseMatrix = MakeAffineMatrix(
					{ scale.x, scale.y, scale.z },
					{ rotation.x, -rotation.y, -rotation.z, rotation.w },
					{ -translate.x, translate.y, translate.z });
				jointWeightData.inverseBindPoseMatrix = Inverse(bindPoseMatrix);

				for (uint32_t weightIndex = 0; weightIndex < bone->mNumWeights; ++weightIndex) {
					jointWeightData.vertexWeights.push_back({
						bone->mWeights[weightIndex].mWeight,
						vertexOffset + bone->mWeights[weightIndex].mVertexId // ★オフセット加算
						});
				}
			}
		}

		// 後方互換：既存コードがmodelData.materialを直接見ている箇所のためにsubMeshes[0]を反映
		if (!modelData.subMeshes.empty()) {
			modelData.material = modelData.subMeshes[0].material;
		}

		// ルートノード木の構築
		modelData.rootNode = ReadNode(scene->mRootNode);

		// ローカルのmodelDataは寿命が尽きるので、キャッシュへ移した先の実体を返す
		auto inserted = modelDataCache.emplace(std::move(filePath), std::move(modelData));
		return inserted.first->second;
	}

	MaterialData Model::LoadMaterialTemplateFile(const std::string& directoryPath, const std::string& filename) {
		MaterialData materialData;
		std::string line;
		std::ifstream file(directoryPath + "/" + filename);
		assert(file.is_open());

		// .mtlファイルを一行ずつ解析してmap_Kd（テクスチャファイルパス指定）を探す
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

					// `-s` オプションによるUVスケール指定が存在すれば抽出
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
