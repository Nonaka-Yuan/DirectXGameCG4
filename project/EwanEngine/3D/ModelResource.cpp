#include "ModelResource.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include "Base/GraphicsDevice.h"
#include "Base/AssetPath.h"
#include "Graphics/TextureManager.h"

using namespace MyMath;

namespace EwanEngine {
	//=============================================================================
	// 内部の道具（キャッシュ・テクスチャ）
	//=============================================================================


	namespace {
		// ===== 共有リソースの置き場所 =====
		/// <summary>
		/// パス → 共有リソース。weak_ptr なのは、全 Model が消えたらVRAMを手放すため。
		/// shared_ptr で持つとシーンを抜けてもモデルが常駐し続けます。
		/// </summary>
		std::unordered_map<std::string, std::weak_ptr<ModelResource>>& ResourceCache() {
			static std::unordered_map<std::string, std::weak_ptr<ModelResource>> cache;
			return cache;
		}

		// ===== マテリアルのテクスチャを読む =====
		/// <summary>マテリアル情報からテクスチャハンドルを解決します。</summary>
		uint32_t ResolveTexture(const MaterialData& material) {
			// .glbに埋め込まれたテクスチャ。textureFilePathはキャッシュキーとしてのみ使う
			if (!material.embeddedTexture.empty()) {
				return TextureManager::GetInstance()->LoadFromMemory(
					material.textureFilePath, material.embeddedTexture.data(), material.embeddedTexture.size());
			}
			if (material.textureFilePath.empty()) {
				return TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			}
			return TextureManager::GetInstance()->Load(material.textureFilePath);
		}

		// ===== PBR のテクスチャを読む =====
		/// <summary>PBR のテクスチャ。無ければ kNoTexture（描く側が白や平らな法線で埋める）</summary>
		uint32_t ResolveTexture(const TextureSource& source) {
			if (source.Empty()) { return ModelResource::kNoTexture; }
			if (!source.embedded.empty()) {
				return TextureManager::GetInstance()->LoadFromMemory(source.path, source.embedded.data(), source.embedded.size());
			}
			return TextureManager::GetInstance()->Load(source.path);
		}
	}

	//=============================================================================
	// 作る・捨てる
	//=============================================================================


	// ===== 共有の SRV 枠を返す =====
	ModelResource::~ModelResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		if (!graphicsDevice) {
			return;
		}

		// 共有SRV枠を返す。インスタンス側（パレット・出力UAV）は Model のデストラクタが返します
		if (hasSkeleton) {
			graphicsDevice->FreeSrvIndex(inputVertexSrvIndex);
			graphicsDevice->FreeSrvIndex(influenceSrvIndex);
		}
	}

	// ===== キャッシュから探す =====
	std::shared_ptr<ModelResource> ModelResource::Find(const std::string& key) {
		auto& cache = ResourceCache();
		auto found = cache.find(key);
		if (found == cache.end()) {
			return nullptr;
		}

		if (std::shared_ptr<ModelResource> alive = found->second.lock()) {
			return alive;
		}

		// 最後の参照が消えた後の抜け殻。次の Build で入れ直すので消しておく
		cache.erase(found);
		return nullptr;
	}

	// ===== 解析したモデルから GPU の物を作ってキャッシュに入れる =====
	std::shared_ptr<ModelResource> ModelResource::Build(const std::string& key, const ModelData& modelData) {
		// --- CPU 側の種 ---
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		auto resource = std::make_shared<ModelResource>();

		resource->source = &modelData;
		resource->bindPoseRoot = modelData.rootNode;
		resource->bindPoseSkeleton = CreateSkeleton(resource->bindPoseRoot);
		resource->hasSkeleton = !modelData.skinClusterData.empty();
		resource->vertexCount = static_cast<uint32_t>(modelData.vertices.size());
		resource->indexCount = static_cast<uint32_t>(modelData.indices.size());
		resource->textureHandle = ResolveTexture(modelData.material);
		resource->baseUvScale = modelData.material.uvScale;

		// --- 頂点バッファ（バインドポーズ） ---
		resource->vertexResource = graphicsDevice->CreateBufferResource(sizeof(Model::VertexData) * resource->vertexCount);
		resource->vertexBufferView.BufferLocation = resource->vertexResource->GetGPUVirtualAddress();
		resource->vertexBufferView.SizeInBytes = sizeof(Model::VertexData) * resource->vertexCount;
		resource->vertexBufferView.StrideInBytes = sizeof(Model::VertexData);

		Model::VertexData* mappedVertex = nullptr;
		resource->vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedVertex));
		std::memcpy(mappedVertex, modelData.vertices.data(), sizeof(Model::VertexData) * resource->vertexCount);
		resource->vertexResource->Unmap(0, nullptr);

		// --- インデックスバッファ ---
		if (resource->indexCount > 0) {
			resource->indexResource = graphicsDevice->CreateBufferResource(sizeof(uint32_t) * resource->indexCount);
			resource->indexBufferView.BufferLocation = resource->indexResource->GetGPUVirtualAddress();
			resource->indexBufferView.SizeInBytes = sizeof(uint32_t) * resource->indexCount;
			resource->indexBufferView.Format = DXGI_FORMAT_R32_UINT;

			uint32_t* mappedIndex = nullptr;
			resource->indexResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedIndex));
			std::memcpy(mappedIndex, modelData.indices.data(), sizeof(uint32_t) * resource->indexCount);
			resource->indexResource->Unmap(0, nullptr);
		}

		// --- スキニング用の共有データ ---
		if (resource->hasSkeleton) {
			const Skeleton& skeleton = resource->bindPoseSkeleton;

			resource->influenceResource = graphicsDevice->CreateBufferResource(sizeof(VertexInfluence) * resource->vertexCount);

			VertexInfluence* mappedInfluence = nullptr;
			resource->influenceResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedInfluence));
			std::memset(mappedInfluence, 0, sizeof(VertexInfluence) * resource->vertexCount); // 0埋め。weightを0にしておく
			// std::span: 先頭のポインタと数をまとめた「配列の見え方」。持ち主ではなく、Map した先をそのまま添字で書く
			std::span<VertexInfluence> influences = { mappedInfluence, resource->vertexCount };

			resource->influenceBufferView.BufferLocation = resource->influenceResource->GetGPUVirtualAddress();
			resource->influenceBufferView.SizeInBytes = UINT(sizeof(VertexInfluence) * resource->vertexCount);
			resource->influenceBufferView.StrideInBytes = sizeof(VertexInfluence);

			// InverseBindPoseMatrixを格納する場所を作成して、単位行列で埋める
			resource->inverseBindPoseMatrices.resize(skeleton.joints.size());
			std::generate(resource->inverseBindPoseMatrices.begin(), resource->inverseBindPoseMatrices.end(), MakeIdentity4x4);

			// ModelのSkinCluster情報を解析しウェイトをマッピング
			for (const auto& jointWeight : modelData.skinClusterData) {
				auto it = skeleton.jointMap.find(jointWeight.first); // jointWeight.firstはjoint名なので、skeletonに対象となるjointが含まれているか判断
				if (it == skeleton.jointMap.end()) {
					continue; // そんな名前のJointは存在しない。なので次に回す
				}

				resource->inverseBindPoseMatrices[(*it).second] = jointWeight.second.inverseBindPoseMatrix;

				for (const auto& vertexWeight : jointWeight.second.vertexWeights) {
					auto& currentInfluence = influences[vertexWeight.vertexIndex];
					for (uint32_t index = 0; index < kNumMaxInfluence; ++index) { // 空いているところに入れる
						if (currentInfluence.weights[index] == 0.0f) {
							currentInfluence.weights[index] = vertexWeight.weight;
							currentInfluence.jointIndices[index] = (*it).second;
							break;
						}
					}
				}
			}

			resource->influenceResource->Unmap(0, nullptr);

			// スキニングCSの入力側SRVは全個体で同じものを見るので、ここで1組だけ作る
			resource->inputVertexSrvIndex = graphicsDevice->AllocateSrvIndex();
			graphicsDevice->CreateBufferSRV(resource->vertexResource.Get(), resource->inputVertexSrvIndex,
				resource->vertexCount, sizeof(Model::VertexData));
			resource->inputVertexSrvHandle = graphicsDevice->GetSrvGPUHandle(resource->inputVertexSrvIndex);

			resource->influenceSrvIndex = graphicsDevice->AllocateSrvIndex();
			graphicsDevice->CreateBufferSRV(resource->influenceResource.Get(), resource->influenceSrvIndex,
				resource->vertexCount, sizeof(VertexInfluence));
			resource->influenceSrvHandle = graphicsDevice->GetSrvGPUHandle(resource->influenceSrvIndex);
		}

		// --- サブメッシュ（形状とテクスチャだけ。マテリアルCBはインスタンス側） ---
		resource->subMeshes.reserve(modelData.subMeshes.size());
		for (const auto& subMeshData : modelData.subMeshes) {
			SubMeshInfo info;
			info.name = subMeshData.name;
			info.indexOffset = subMeshData.indexOffset;
			info.indexCount = subMeshData.indexCount;
			info.textureHandle = ResolveTexture(subMeshData.material);
			info.uvScale = subMeshData.material.uvScale;
			const PbrMaterialData& pbr = subMeshData.material.pbr;
			info.pbr = pbr;
			// テクスチャのバイト列は持たない（ハンドルにしたら要らない）
			info.pbr.metallicRoughness = {};
			info.pbr.normal = {};
			info.pbr.emissiveTexture = {};
			info.pbr.occlusion = {};
			info.metallicRoughnessTexture = ResolveTexture(pbr.metallicRoughness);
			info.normalTexture = ResolveTexture(pbr.normal);
			info.emissiveTexture = ResolveTexture(pbr.emissiveTexture);
			info.occlusionTexture = ResolveTexture(pbr.occlusion);
			resource->subMeshes.push_back(info);
		}

		ResourceCache()[key] = resource;
		return resource;
	}

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== キャッシュを空にする =====
	void ModelResource::Finalize() {
		ResourceCache().clear();
	}
}
