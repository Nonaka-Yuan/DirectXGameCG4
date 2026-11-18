// Model の読み込み（assimp を使うのはこのファイルだけ）。Model.cpp から担当ごとに分けたもの（クラスは同じ）
#include <fstream>
#include <sstream>
#include <cassert>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <numbers>
#include <unordered_map>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include "Model.h"
#include "Base/FrameTimer.h"
#include "ModelResource.h"
#include "ModelInternal.h"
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

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// 読んだモデルの置き場所
	//=============================================================================


	namespace detail {
		// ===== パス → 解析済みのモデル =====
		std::unordered_map<std::string, ModelData>& ModelDataCache() {
			static std::unordered_map<std::string, ModelData> cache;
			return cache;
		}
	}

	//=============================================================================
	// 内部の道具（assimp の材質を読む）
	//=============================================================================


	namespace {
		// ===== 材質のテクスチャを1枚読む =====
		/// <summary>材質の type の1枚目のテクスチャ。.glb の埋め込み（"*0" のような参照）ならバイト列を写す</summary>
		TextureSource ReadTexture(const aiScene* scene, const aiMaterial* material, aiTextureType type,
			const std::string& filePath, const std::string& directoryPath) {
			TextureSource source;
			if (material->GetTextureCount(type) == 0) { return source; }
			aiString texturePath;
			material->GetTexture(type, 0, &texturePath);
			const aiTexture* embedded = scene->GetEmbeddedTexture(texturePath.C_Str());
			if (embedded) {
				// mHeight==0 は圧縮済み(PNG/JPG等)で、mWidth がバイト数
				if (embedded->mHeight != 0) { return source; }
				const uint8_t* raw = reinterpret_cast<const uint8_t*>(embedded->pcData);
				source.embedded.assign(raw, raw + embedded->mWidth);
				source.path = filePath + texturePath.C_Str(); // 他のモデルとキャッシュが重ならない鍵
			} else {
				source.path = directoryPath + "/" + texturePath.C_Str();
			}
			return source;
		}

		// ===== PBR の値とテクスチャを読む =====
		/// <summary>glTF の PBR の値とテクスチャを読む。PBR の値が無い（OBJ など）なら fromFile は false のまま</summary>
		void ReadPbrMaterial(const aiScene* scene, const aiMaterial* material, const std::string& filePath,
			const std::string& directoryPath, PbrMaterialData& out) {
			float metallic = 0.0f;
			if (material->Get(AI_MATKEY_METALLIC_FACTOR, metallic) != aiReturn_SUCCESS) { return; }
			out.fromFile = true;
			out.metallic = metallic;
			float roughness = 1.0f;
			if (material->Get(AI_MATKEY_ROUGHNESS_FACTOR, roughness) == aiReturn_SUCCESS) { out.roughness = roughness; }
			aiColor4D base(1.0f, 1.0f, 1.0f, 1.0f);
			if (material->Get(AI_MATKEY_BASE_COLOR, base) == aiReturn_SUCCESS) { out.baseColor = { base.r, base.g, base.b, base.a }; }
			aiColor3D emissive(0.0f, 0.0f, 0.0f);
			if (material->Get(AI_MATKEY_COLOR_EMISSIVE, emissive) == aiReturn_SUCCESS) {
				float strength = 1.0f;
				material->Get(AI_MATKEY_EMISSIVE_INTENSITY, strength);
				out.emissive = { emissive.r * strength, emissive.g * strength, emissive.b * strength };
			}
			// 金属っぽさ・ざらつきのテクスチャは、assimp の版によって置き場所が違う
			for (aiTextureType type : { aiTextureType_METALNESS, aiTextureType_DIFFUSE_ROUGHNESS, aiTextureType_UNKNOWN }) {
				out.metallicRoughness = ReadTexture(scene, material, type, filePath, directoryPath);
				if (!out.metallicRoughness.Empty()) { break; }
			}
			out.normal = ReadTexture(scene, material, aiTextureType_NORMALS, filePath, directoryPath);
			out.emissiveTexture = ReadTexture(scene, material, aiTextureType_EMISSIVE, filePath, directoryPath);
			for (aiTextureType type : { aiTextureType_LIGHTMAP, aiTextureType_AMBIENT_OCCLUSION }) {
				out.occlusion = ReadTexture(scene, material, type, filePath, directoryPath);
				if (!out.occlusion.Empty()) { break; }
			}
		}
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== ノードの木を左手系に直して写す =====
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

	// ===== モデルのファイルを読む（読んだ物は使い回す） =====
	const ModelData& Model::LoadModelFile(const std::string& directoryPath, const std::string& filename) {
		// --- 読んだことがあれば、それを返す ---
		// 同じファイルを何度もパースしないためのキャッシュ。
		// assimp のパースはロード時間を支配するので、一度だけ読んで使い回す。
		// GPUバッファ側の共有は ModelResource が担当する。
		auto& modelDataCache = detail::ModelDataCache();

		std::string filePath = directoryPath + "/" + filename;

		auto cached = modelDataCache.find(filePath);
		if (cached != modelDataCache.end()) {
			return cached->second;
		}

		// --- assimp で開く ---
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

		// --- メッシュごとに頂点・インデックス・材質・骨を写す ---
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
				ReadPbrMaterial(scene, material, filePath, directoryPath, subMeshData.material.pbr);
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

				// assimp の mOffsetMatrix は「逆バインド行列」（右手系）。いったん逆にしてバインド姿勢へ戻し、
				// SRT に分けて左手系に直してから、もう一度逆にして左手系の逆バインド行列を作る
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

		// --- 全体の材質・ノードの木を入れてキャッシュへ ---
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

	// ===== .mtl のテクスチャと UV の拡大を読む =====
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
