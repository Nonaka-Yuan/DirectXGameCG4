#include "Model.h"

#include <fstream>
#include <sstream>
#include <cassert>
#include <cmath>
#include <cstring> 
#include <algorithm>
#include <numbers>
#include <unordered_map>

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
	DirectionalLight* Model::defaultDirectionalLight_ = nullptr;
	PointLight* Model::defaultPointLight_ = nullptr;
	std::unique_ptr<PointLight> Model::dummyPointLight_ = nullptr;
	SpotLight* Model::defaultSpotLight_ = nullptr;
	std::unique_ptr<SpotLight> Model::dummySpotLight_ = nullptr;

	//=============================================================================
	// 共有の値・ゲームを替えたときの片付け
	//=============================================================================


	// ===== 既定の映り込みの絵のパス =====
	std::string DefaultEnvironmentMapPath() {
		return EngineAsset("resources/skybox/sky_city.dds");
	}

	// ===== ゲームを替えたときにキャッシュを空にする =====
	void Model::ClearGameCaches() {
		// どれもキーが "resources/..." の相対パスです。**残すと、次のゲームの同じ名前のファイルに前のゲームの中身が返ります**
		detail::ModelDataCache().clear();
		ModelResource::Finalize();
		Animatior::Finalize();

		// ライトの実体はゲームが持っていたもの。消えた後も指したままにしない
		defaultDirectionalLight_ = nullptr;
		defaultPointLight_ = nullptr;
		defaultSpotLight_ = nullptr;
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== この体だけの SRV 枠を返す =====
	Model::~Model() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		if (!graphicsDevice) {
			return;
		}

		// この機体専用に確保したSRV枠を返す。共有部（入力頂点・ウェイト）は ModelResource が返します。
		// これを忘れると、敵を沸かせ続けたときに128枠のヒープが一方通行で埋まります
		if (hasSkeleton_) {
			for (const auto& copy : skinCluster_.palettes) { graphicsDevice->FreeSrvIndex(copy.srvIndex); }
			graphicsDevice->FreeSrvIndex(outputUavIndex_);
		}
	}

	// ===== resources/ の OBJ から作る =====
	std::unique_ptr<Model> Model::CreateFromOBJ(const std::string& modelName) {
		// 1. メモリを確保
		std::unique_ptr<Model> model = std::make_unique<Model>();

		std::string directoryPath = "resources/" + modelName;
		std::string fileName = modelName + ".obj";

		// 2. 初期化
		model->Initialize(directoryPath, fileName);

		return model;
	}

	// ===== フォルダとファイル名から作る =====
	std::unique_ptr<Model> Model::CreateFromFile(const std::string& directoryPath, const std::string& filename) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		model->Initialize(directoryPath, filename);
		return model;
	}

	// ===== resources/ の glTF / glb から作る =====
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

	// ===== 読んだ元のデータを聞く =====
	const ModelData* Model::GetModelData() const {
		return resource_ ? resource_->source : nullptr;
	}

	// ===== 共有部を借りて、この体の状態を用意する =====
	void Model::Initialize(const std::string& directoryPath, const std::string& filename) {

		GraphicsDevice* graphicsDevice = GraphicsDevice::GetInstance();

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

		// --- マテリアル ---
		// マテリアルバッファの初期化。機体ごとに色やUVを変えられるよう個別に持つ
		materialData = materialConstant.Data();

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

		// --- サブメッシュ ---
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
				subMesh.materialConstant = std::make_unique<FrameConstant<Material>>();
				subMesh.materialData = subMesh.materialConstant->Data();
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

	// ===== 球を作る =====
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

	// ===== 球の頂点とマテリアルを用意する =====
	void Model::InitializeSphere(uint32_t textureHandle) {
		// --- 頂点を作る ---
		textureHandle_ = textureHandle;
		GraphicsDevice* graphicsDevice = GraphicsDevice::GetInstance();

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

		// --- 頂点バッファ ---
		// 頂点バッファの割り当て
		vertexResource = graphicsDevice->CreateBufferResource(sizeof(VertexData) * vertexCount);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::memcpy(vertexData, vertices.data(), sizeof(VertexData) * vertexCount);
		vertexResource->Unmap(0, nullptr);

		// --- マテリアル ---
		// マテリアルの割り当て
		materialData = materialConstant.Data();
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

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== アニメーションを進めて描く準備をする =====
	void Model::Update(WorldTransform& worldTransform, const Camera& camera) {
		(void)camera;
		AdvanceAnimation();
		PrepareDraw(worldTransform);
	}

	// ===== アニメーションを進めて姿勢を作る =====
	void Model::AdvanceAnimation(float seconds) {
		// --- 時刻を進める ---
		// アニメーション時間の進行。再生時刻は体ごとに独立しているので、
		// 同じクリップを共有していても各機体は別々のポーズになる
		if (hasAnimation_) {
			animationTime_ += animationSpeed_ * seconds; // 再生位置は見た目だけなので秒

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

			// --- 姿勢を作る ---
			if (hasSkeleton_) {
				ApplyAnimation(skeleton_, *animation_, animationTime_);

				// 切り替えの途中なら、切り替えた瞬間の姿勢と混ぜる
				if (fadeDuration_ > 0.0f) {
					fadeElapsed_ += seconds;
					const float t = (std::min)(fadeElapsed_ / fadeDuration_, 1.0f);
					const float w = t * t * (3.0f - 2.0f * t); // smoothstep。始めと終わりをゆっくりにして、切り替えの継ぎ目を目立たせない
					for (Joint& joint : skeleton_.joints) {
						const QuaternionTransform& from = fadeFrom_[joint.index];
						joint.transform.translate = Lerp(from.translate, joint.transform.translate, w);
						joint.transform.scale = Lerp(from.scale, joint.transform.scale, w);
						joint.transform.rotate = Slerp(from.rotate, joint.transform.rotate, w);
					}
					if (t >= 1.0f) {
						fadeDuration_ = 0.0f;
						fadeFrom_.clear();
					}
				}

				// 上半身レイヤー: 指定した部分木だけを別クリップで上書きする
				UpdateAnimationLayer(seconds);

				// 最後に上半身の追従などの追加回転を掛ける。
				// 毎フレーム上書きされる前提なので、ここで掛ける限り回転は累積しない
				ApplyJointAdditiveRotations();

				// 骨に付けた物が同じ更新で付いてくるよう、骨の行列もここで作る
				EwanEngine::Update(skeleton_);
			}
		}
	}

	// ===== 骨の行列を作ってスキニングし、ワールド行列を写す =====
	void Model::PrepareDraw(WorldTransform& worldTransform) {
		// スケルトンの有無によってワールド行列の適用方法やスキニングの実行を分ける
		if (hasSkeleton_) {
			// 今のフレームの枠のパレットに書く（前のフレームの分は GPU が読んでいるかもしれない）
			skinCluster_.SelectFrame(GraphicsDevice::GetInstance()->GetFrameIndex());
			EwanEngine::Update(skeleton_);
			EwanEngine::Update(skinCluster_, skeleton_);
			DispatchSkinning(); // GPUスキニングのコンピュートシェーダを実行
			worldTransform.TransferMatrix(worldTransform.matWorld_);
		} else {
			UpdateNodeRecursive(rootNode_, worldTransform.matWorld_);
			worldTransform.TransferMatrix(rootNode_.worldMatrix);
		}
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 描く前にパイプラインを積む =====
	void Model::PreDraw(BlendMode blendMode) {
		auto commandList = GraphicsDevice::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kObject3d)
		);

		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kObject3d, blendMode)
		);

		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	// ===== 描いた後（今は何もしない） =====
	void Model::PostDraw() {
		// 空でOK
	}

	// ===== 自分のテクスチャで描く =====
	void Model::Draw(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor) {
		Draw(worldTransform, camera, textureHandle_, objectColor);
	}

	// ===== 使うパイプラインを選ぶ =====
	PipelineType Model::GetPipelineType() const {
		// 布か通常の3Dオブジェクトかでパイプラインを分ける
		return clothPoints_.empty() ? PipelineType::kObject3d : PipelineType::kCloth3d;
	}

	namespace {
		// ===== 影を光線で調べる版で描くか =====
		/// <summary>TLAS があるときの普通の3Dモデルは、影を光線で調べる版のパイプライン（表の "Object3dRT"）で描く</summary>
		bool UsesRaytracedPipeline(PipelineType type, D3D12_GPU_VIRTUAL_ADDRESS tlas) {
			return tlas != 0 && type == PipelineType::kObject3d && GraphicsPipeline::GetInstance()->GetRootSignature("Object3dRT");
		}
	}

	// ===== パイプラインを積む =====
	void Model::BindPipeline() const {
		auto commandList = GraphicsDevice::GetInstance()->GetCommandList();
		const PipelineType pipelineType = GetPipelineType();
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		// ブレンドはモデルごとに持つ。PreDraw の引数はここで上書きされるので届かない（SetBlendMode 参照）
		if (UsesRaytracedPipeline(pipelineType, raytracingScene_)) {
			commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("Object3dRT"));
			commandList->SetPipelineState(pipelines->GetPipelineState("Object3dRT", blendMode_));
			return;
		}
		commandList->SetGraphicsRootSignature(pipelines->GetRootSignature(pipelineType));
		commandList->SetPipelineState(pipelines->GetPipelineState(pipelineType, blendMode_));
	}

	// ===== 頂点とインデックスを積む =====
	bool Model::BindGeometry(ID3D12GraphicsCommandList* commandList) const {
		if (!clothVertices_.empty() || vertexCount == 0) { return false; }
		const D3D12_VERTEX_BUFFER_VIEW vbv = hasSkeleton_ ? outputVertexBufferView_ : vertexBufferView;
		commandList->IASetVertexBuffers(0, 1, &vbv);
		if (indexCount_ > 0) { commandList->IASetIndexBuffer(&indexBufferView_); }
		return true;
	}

	// ===== 見えているサブメッシュを PBR の形で順に渡す =====
	void Model::ForEachVisibleSubMesh(const std::function<void(const PbrSubMesh&)>& function) const {
		if (subMeshes_.empty()) {
			PbrSubMesh whole;
			whole.indexed = indexCount_ > 0;
			whole.count = indexCount_ > 0 ? indexCount_ : vertexCount;
			whole.baseColorTexture = textureHandle_;
			// サブメッシュが1つのモデルも、ファイルの PBR の値で描く
			if (resource_ && !resource_->subMeshes.empty()) {
				const ModelResource::SubMeshInfo& info = resource_->subMeshes.front();
				whole.pbr = &info.pbr;
				whole.metallicRoughnessTexture = info.metallicRoughnessTexture;
				whole.normalTexture = info.normalTexture;
				whole.emissiveTexture = info.emissiveTexture;
				whole.occlusionTexture = info.occlusionTexture;
			}
			function(whole);
			return;
		}
		for (size_t i = 0; i < subMeshes_.size(); ++i) {
			const SubMesh& subMesh = subMeshes_[i];
			if (!subMesh.visible) { continue; }
			PbrSubMesh part;
			part.indexOffset = subMesh.indexOffset;
			part.count = subMesh.indexCount;
			part.baseColorTexture = subMesh.textureHandle;
			// インスタンスのサブメッシュは共有部の並びをそのまま写したもの（同じ番号が同じ区切り）
			if (resource_ && i < resource_->subMeshes.size()) {
				const ModelResource::SubMeshInfo& info = resource_->subMeshes[i];
				part.pbr = &info.pbr;
				part.metallicRoughnessTexture = info.metallicRoughnessTexture;
				part.normalTexture = info.normalTexture;
				part.emissiveTexture = info.emissiveTexture;
				part.occlusionTexture = info.occlusionTexture;
			}
			function(part);
		}
	}

	// ===== レイトレの BLAS の材料を渡す =====
	bool Model::GetRayGeometry(RayGeometry& out) const {
		if (!clothVertices_.empty() || vertexCount == 0) { return false; }
		out = {};
		if (hasSkeleton_) {
			out.vertexBuffer = outputVerticesResource_.Get();
			out.vertices = outputVertexBufferView_.BufferLocation;
			out.dynamic = true;
		} else {
			out.vertexBuffer = resource_ ? resource_->vertexResource.Get() : vertexResource.Get();
			out.vertices = vertexBufferView.BufferLocation;
		}
		if (!out.vertexBuffer) { return false; }
		out.vertexCount = vertexCount;
		out.vertexStride = sizeof(VertexData);
		if (indexCount_ > 0) {
			out.indexBuffer = resource_ ? resource_->indexResource.Get() : indexResource_.Get();
			out.indices = indexBufferView_.BufferLocation;
			out.indexCount = indexCount_;
			out.indexFormat = indexBufferView_.Format;
		}
		return true;
	}

	// ===== テクスチャを決めて描く =====
	void Model::Draw(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor) {
		BindPipeline();
		DrawBound(worldTransform, camera, textureHandle, objectColor);
	}

	// ===== 積んだパイプラインのまま、自分のテクスチャで描く =====
	void Model::DrawBound(const WorldTransform& worldTransform, const Camera& camera, ObjectColor* objectColor) {
		DrawBound(worldTransform, camera, textureHandle_, objectColor);
	}

	// ===== 積んだパイプラインのまま描く =====
	void Model::DrawBound(const WorldTransform& worldTransform, const Camera& camera, uint32_t textureHandle, ObjectColor* objectColor) {
		// --- 光が無いとき用の消えた光を用意する ---
		auto commandList = GraphicsDevice::GetInstance()->GetCommandList();

		// ダミー用静的ライトオブジェクトの初期生成
		if (!dummyPointLight_) {
			dummyPointLight_ = std::make_unique<PointLight>();
			dummyPointLight_->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
			dummyPointLight_->data->intensity = 0.0f;
		}
		if (!dummySpotLight_) {
			dummySpotLight_ = std::make_unique<SpotLight>();
			dummySpotLight_->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
			dummySpotLight_->data->active = 0;
		}

		// --- 頂点とインデックスを積む ---
		// スキニング有効時はCompute Skinningの出力バッファを、それ以外は標準の頂点バッファをセット
		D3D12_VERTEX_BUFFER_VIEW vbv = hasSkeleton_ ? outputVertexBufferView_ : vertexBufferView;
		if (!clothVertices_.empty()) {
			// 布はそのフレームのリングに写して描く（GPU が前のフレームの形を読んでいる間に上書きしない）
			const UINT bytes = static_cast<UINT>(sizeof(VertexData) * clothVertices_.size());
			const auto allocation = GraphicsDevice::GetInstance()->AllocateUpload(bytes);
			std::memcpy(allocation.cpu, clothVertices_.data(), bytes);
			vbv = { allocation.gpu, bytes, static_cast<UINT>(sizeof(VertexData)) };
		}
		commandList->IASetVertexBuffers(0, 1, &vbv);
		commandList->IASetIndexBuffer(&indexBufferView_);

		// --- 共通の定数を積む ---
		// ★共通の定数バッファ（Transform/Light/Camera/ObjectColor/環境マップ）は
		//   サブメッシュ間で共有するので、ループの外で1回だけセットする
		commandList->SetGraphicsRootConstantBufferView(1, worldTransform.GetGpuAddress());

		// 平行光源の適用
		DirectionalLight* lightToUse = directionalLight_ ? directionalLight_ : defaultDirectionalLight_;
		if (lightToUse) {
			commandList->SetGraphicsRootConstantBufferView(3, lightToUse->GetGPUVirtualAddress());
		}
		commandList->SetGraphicsRootConstantBufferView(4, camera.GetGpuAddress());

		// オブジェクトカラーの適用
		ObjectColor* colorToUse = objectColor ? objectColor : defaultObjectColor_.get();
		commandList->SetGraphicsRootConstantBufferView(5, colorToUse->GetGpuAddress());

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
		// 影を光線で調べる版なら、光線を飛ばす先（TLAS）も渡す（BindPipeline と同じ条件で選んでいる）
		if (UsesRaytracedPipeline(GetPipelineType(), raytracingScene_)) {
			commandList->SetGraphicsRootShaderResourceView(9, raytracingScene_);
		}

		// --- 描く ---
		if (!subMeshes_.empty()) {
			// マルチメッシュ・マルチマテリアル：サブメッシュごとにマテリアル/テクスチャを切り替えて描画
			// 呼び出し側が明示的に別テクスチャを渡した場合（textureHandle != textureHandle_）は全サブメッシュに強制適用
			bool overrideTexture = (textureHandle != textureHandle_);
			for (const auto& subMesh : subMeshes_) {
				// 非表示のサブメッシュは飛ばす（武器の持ち替えなど）
				if (!subMesh.visible) {
					continue;
				}
				commandList->SetGraphicsRootConstantBufferView(0, subMesh.materialConstant->GpuAddress());
				uint32_t texToUse = overrideTexture ? textureHandle : subMesh.textureHandle;
				commandList->SetGraphicsRootDescriptorTable(2, TextureManager::GetInstance()->GetSrvHandleGPU(texToUse));
				commandList->DrawIndexedInstanced(subMesh.indexCount, 1, subMesh.indexOffset, 0, 0);
			}
		} else {
			// 従来通り：単一メッシュ・単一マテリアル
			commandList->SetGraphicsRootConstantBufferView(0, materialConstant.GpuAddress());
			commandList->SetGraphicsRootDescriptorTable(2, TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle));

			if (indexCount_ > 0) {
				commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
			} else {
				commandList->DrawInstanced(vertexCount, 1, 0, 0);
			}
		}
	}

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== 共有の物を全部捨てる =====
	void Model::Finalize() {
		dummyPointLight_.reset();
		dummySpotLight_.reset();

		// 共有リソースとアニメーションのキャッシュも畳む。
		// Model の実体は既に全て破棄されている前提なので、参照が残ることはない
		ModelResource::Finalize();
		Animatior::Finalize();
	}

}
