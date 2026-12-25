#include "Primitive.h"

#include <numbers>
#include <cmath>
#include <cassert>
#include <algorithm>

#include "Base/GraphicsDevice.h"
#include "Base/FrameTimer.h"
#include "Graphics/TextureManager.h"

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 壊す（GPU の物は持ち主が後で手放す） =====
	Primitive::~Primitive() {
		// 0（未確保）は FreeSrvIndex が予約枠として無視します
		if (GraphicsDevice* graphicsDevice = GraphicsDevice::GetInstance()) {
			// インスタンスの配列（instancing_）は自分で GPU が使い終わってから手放す
		}
	}

	// ===== 輪を作る =====
	// リング形状のPrimitiveインスタンスを生成
	std::unique_ptr<Primitive> Primitive::CreateRing(const RingDesc& desc, uint32_t textureHandle) {
		auto primitive = std::make_unique<Primitive>();
		primitive->Initialize(desc, textureHandle);
		return primitive;
	}

	// ===== 筒を作る =====
	// シリンダー形状のPrimitiveインスタンスを生成
	std::unique_ptr<Primitive> Primitive::CreateCylinder(const CylinderDesc& desc, uint32_t textureHandle) {
		auto primitive = std::make_unique<Primitive>();
		primitive->Initialize(desc, textureHandle);
		return primitive;
	}

	// ===== 輪として用意する =====
	// リング形状として初期化処理を行います
	void Primitive::Initialize(const RingDesc& desc, uint32_t textureHandle) {
		shapeType_ = ShapeType::kRing;
		ringDesc_ = desc;
		InitializeCommon(textureHandle);
	}

	// ===== 筒として用意する =====
	// シリンダー形状として初期化処理を行います
	void Primitive::Initialize(const CylinderDesc& desc, uint32_t textureHandle) {
		shapeType_ = ShapeType::kCylinder;
		cylinderDesc_ = desc;
		InitializeCommon(textureHandle);
	}

	// ===== 球を作る =====
	std::unique_ptr<Primitive> Primitive::CreateSphere(const SphereDesc& desc, uint32_t textureHandle) {
		auto primitive = std::make_unique<Primitive>();
		primitive->Initialize(desc, textureHandle);
		return primitive;
	}

	// ===== 球として用意する =====
	// 球形状として初期化処理を行います
	void Primitive::Initialize(const SphereDesc& desc, uint32_t textureHandle) {
		shapeType_ = ShapeType::kSphere;
		sphereDesc_ = desc;
		InitializeCommon(textureHandle);
	}

	// ===== 形に関わらず同じ用意をする =====
	// 各形状に共通する初期化プロセスのまとめ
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

	//=============================================================================
	// 形を作る
	//=============================================================================


	// ===== 形の種類ごとに頂点を作る =====
	// 現在の形状タイプに応じてローカルメッシュを分岐生成
	void Primitive::GenerateMesh() {
		switch (shapeType_) {
		case ShapeType::kRing:
			GenerateRingMesh();
			break;
		case ShapeType::kCylinder:
			GenerateCylinderMesh();
			break;
		case ShapeType::kSphere:
			GenerateSphereMesh();
			break;
		}
	}

	// ===== 球の頂点と三角形 =====
	// 球形状用のメッシュを計算し、配列に展開
	void Primitive::GenerateSphereMesh() {
		vertices_.clear();
		indices_.clear();

		const uint32_t segments = (std::max)(3u, sphereDesc_.segments);  // 経度方向
		const uint32_t rings = (std::max)(2u, sphereDesc_.rings);        // 緯度方向
		const float radius = sphereDesc_.radius;
		const float pi = std::numbers::pi_v<float>;

		vertices_.reserve(static_cast<size_t>(segments + 1) * (rings + 1));

		// --- 頂点 ---
		// 極を含めて緯度を rings 段に割る。極の行も頂点を並べておくと、
		// UVが経度ごとに違う値を持てるので、極の周りでテクスチャが捻れない
		for (uint32_t y = 0; y <= rings; ++y) {
			float v = static_cast<float>(y) / static_cast<float>(rings);
			float polar = v * pi;              // 0（上の極）〜π（下の極）
			float sinPolar = std::sin(polar);
			float cosPolar = std::cos(polar);

			for (uint32_t x = 0; x <= segments; ++x) {
				float u = static_cast<float>(x) / static_cast<float>(segments);
				float azimuth = u * pi * 2.0f;

				VertexData vertex{};
				vertex.position = {
					radius * sinPolar * std::cos(azimuth),
					radius * cosPolar,
					radius * sinPolar * std::sin(azimuth),
					1.0f
				};
				// U:経度（1周で0→1） V:上の極(0)〜下の極(1)
				vertex.texcoord = { u, v };
				vertices_.push_back(vertex);
			}
		}

		// --- 三角形（隣り合う2行の四角を2枚の三角形に） ---
		const uint32_t stride = segments + 1;
		for (uint32_t y = 0; y < rings; ++y) {
			for (uint32_t x = 0; x < segments; ++x) {
				uint32_t topLeft = y * stride + x;
				uint32_t topRight = topLeft + 1;
				uint32_t bottomLeft = (y + 1) * stride + x;
				uint32_t bottomRight = bottomLeft + 1;

				// 極の行は片側が潰れて面積0の三角形になるが、
				// 分岐して省くほどの数ではないのでそのまま積む
				indices_.push_back(topLeft);
				indices_.push_back(bottomLeft);
				indices_.push_back(topRight);

				indices_.push_back(topRight);
				indices_.push_back(bottomLeft);
				indices_.push_back(bottomRight);
			}
		}

		vertexCount_ = static_cast<uint32_t>(vertices_.size());
		indexCount_ = static_cast<uint32_t>(indices_.size());
	}

	// ===== 輪の頂点と三角形 =====
	// リング形状用のメッシュを計算し、配列に展開
	void Primitive::GenerateRingMesh() {
		vertices_.clear();
		indices_.clear();

		const uint32_t segments = (std::max)(3u, ringDesc_.segments);
		const float inner = ringDesc_.innerRadius;
		const float outer = ringDesc_.outerRadius;

		vertices_.reserve((segments + 1) * 2);

		// --- 頂点（外周と内周を交互に並べる） ---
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

			// U:円周方向 V:外周(0)〜内周(1)
			outerVertex.texcoord = { t, 0.0f };
			innerVertex.texcoord = { t, 1.0f };

			vertices_.push_back(outerVertex);
			vertices_.push_back(innerVertex);
		}

		// --- 三角形 ---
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

	// ===== 筒の頂点と三角形 =====
	// シリンダー形状用のメッシュを計算し、配列に展開
	void Primitive::GenerateCylinderMesh() {
		vertices_.clear();
		indices_.clear();

		const uint32_t segments = (std::max)(3u, cylinderDesc_.segments);
		const float radiusTop = cylinderDesc_.radiusTop;
		const float radiusBottom = cylinderDesc_.radiusBottom;
		const float halfHeight = cylinderDesc_.height * 0.5f;

		vertices_.reserve((segments + 1) * 2);

		// --- 頂点（上と下を交互に並べる） ---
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

		// --- 三角形 ---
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

		vertexCount_ = static_cast<uint32_t>(vertices_.size());
		indexCount_ = static_cast<uint32_t>(indices_.size());
	}

	//=============================================================================
	// GPU の物を作る
	//=============================================================================


	// ===== 頂点バッファを作る =====
	// 頂点バッファリソースを作成し、頂点データをGPUへ転送
	void Primitive::CreateVertexResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		vertexResource_ = graphicsDevice->CreateBufferResource(sizeof(VertexData) * vertexCount_);
		vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		std::copy(vertices_.begin(), vertices_.end(), vertexData);
		vertexResource_->Unmap(0, nullptr);
	}

	// ===== インデックスバッファを作る =====
	// インデックスバッファリソースを作成し、インデックスデータをGPUへ転送
	void Primitive::CreateIndexResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		indexResource_ = graphicsDevice->CreateBufferResource(sizeof(uint32_t) * indexCount_);
		indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
		indexBufferView_.SizeInBytes = sizeof(uint32_t) * indexCount_;
		indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* indexData = nullptr;
		indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData));
		std::copy(indices_.begin(), indices_.end(), indexData);
		indexResource_->Unmap(0, nullptr);
	}

	// ===== マテリアルの値を用意する =====
	// マテリアルの値を用意する（専用の定数バッファは作らない）
	void Primitive::CreateMaterialResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		materialData_ = materialConstant_.Data();

		materialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData_->uvTransform = MakeIdentity4x4();
	}

	// ===== インスタンスの値の入れ物を作る =====
	// インスタンシング用の構造化バッファリソースを作成し、マッピングを行う
	void Primitive::CreateInstancingResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// 毎フレーム書き直すので、フレームの数だけ複製を持つ（GPU が前のフレームの分を読んでいる間に上書きしない）
		instancing_.Create(sizeof(TransformationMatrix) * kInstanceCount);
		instancingData_ = instancing_.As<TransformationMatrix>();

		instancingData_[0].WVP = MakeIdentity4x4();
		instancingData_[0].color = { 1.0f, 1.0f, 1.0f, 1.0f };
	}

	// ===== インスタンスの値の SRV を作る =====
	// インスタンシングバッファ用のShaderResourceView（SRV）を作成・登録
	void Primitive::CreateInstancingSRV() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		instancing_.CreateStructuredSrv(kInstanceCount, sizeof(TransformationMatrix));

		(void)graphicsDevice;
	}

	//=============================================================================
	// 設定
	//=============================================================================


	// ===== 輪の向きの決め方を替える =====
	// モード切り替え（Ring限定。形状が変わるため頂点バッファを再生成する）
	void Primitive::SetMode(RingMode mode) {
		if (shapeType_ != ShapeType::kRing) {
			return;
		}
		if (ringDesc_.mode == mode) {
			return;
		}
		ringDesc_.mode = mode;
		GenerateMesh();
		CreateVertexResource();
		CreateIndexResource();
	}

	// ===== 基準の色を決める =====
	// 基準となるカラーを設定
	void Primitive::SetColor(const MyMath::Vector4& color) {
		baseColor_ = color;
		if (!isPlaying_) {
			currentAlpha_ = baseColor_.w;
		}
		UpdateObjectColor();
	}

	// ===== 今の色を聞く =====
	// 現在設定されているカラーを取得
	MyMath::Vector4 Primitive::GetColor() const {
		return objectColor_ ? objectColor_->GetColor() : baseColor_;
	}

	// ===== 基準の色と今の透明度を合わせて写す =====
	// 基準色と現在のアニメーションアルファ値を統合し、ObjectColorクラスを介してGPUへ即時転送
	void Primitive::UpdateObjectColor() {
		if (!objectColor_) {
			return;
		}
		objectColor_->SetColor({ baseColor_.x, baseColor_.y, baseColor_.z, currentAlpha_ });
	}

	//=============================================================================
	// 再生・更新
	//=============================================================================


	// ===== 大きさと透明度の変化を始める =====
	// 指定した時間をかけてスケールとアルファ値を補間しながらアニメーションを再生
	void Primitive::Play(int durationFrames, float startScale, float endScale, float startAlpha, float endAlpha) {
		durationFrames_ = (std::max)(1, durationFrames);
		startScale_ = startScale;
		endScale_ = endScale;
		startAlpha_ = startAlpha;
		endAlpha_ = endAlpha;

		elapsedFrames_ = 0;
		scale_ = startScale_;
		currentAlpha_ = startAlpha_;
		UpdateObjectColor();

		isPlaying_ = true;
		finished_ = false;
	}

	// ===== UV を流し、変化を1フレーム進める =====
	// 毎フレームの更新処理を行います
	void Primitive::Update() {
		// UV のずれは 0〜1 に収める（小数部だけ残す）。大きくなり続けて精度が落ちないように
		uvOffset_.x += uvScrollSpeed_.x * kFixedDeltaTime;
		uvOffset_.y += uvScrollSpeed_.y * kFixedDeltaTime;
		uvOffset_.x = uvOffset_.x - std::floor(uvOffset_.x);
		uvOffset_.y = uvOffset_.y - std::floor(uvOffset_.y);

		if (!isPlaying_) {
			return;
		}

		// 経過はフレームで数える（何フレーム目に終わるかがぶれない）
		++elapsedFrames_;
		const float t = (std::min)(1.0f, static_cast<float>(elapsedFrames_) / static_cast<float>(durationFrames_));

		scale_ = startScale_ + (endScale_ - startScale_) * t;
		currentAlpha_ = startAlpha_ + (endAlpha_ - startAlpha_) * t;
		UpdateObjectColor();

		if (t >= 1.0f) {
			isPlaying_ = false;
			finished_ = true;
		}
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== UV の行列を作り直す =====
	// マテリアルの定数バッファデータ（主にUVスクロール行列）を更新
	void Primitive::UpdateMaterialData() {
		if (materialData_ == nullptr) {
			return;
		}
		materialData_->uvTransform = MakeTranslateMatrix({ uvOffset_.x, uvOffset_.y, 0.0f });
	}

	// ===== ワールド行列を作る（輪はカメラへ向ける） =====
	// カメラ情報と自身のトランスフォームから、ワールド行列を計算
	MyMath::Matrix4x4 Primitive::MakeWorldMatrix(const Camera& camera) const {
		Matrix4x4 matScale = MakeScaleMatrix({
			scale_ * scaleVector_.x, scale_ * scaleVector_.y, scale_ * scaleVector_.z });
		Matrix4x4 matTranslate = MakeTranslateMatrix(position_);

		const bool useBillboard = (shapeType_ == ShapeType::kRing && ringDesc_.mode == RingMode::kBillboard2D);

		if (useBillboard) {
			Matrix4x4 matRotate = MakeRotateZMatrix(rotation_.z);

			// ビュー行列の回転部分（左上 3x3）を転置して入れる。回転行列の転置は逆回転なので、
			// カメラの回転を打ち消し、板がいつもカメラの方を向く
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
			Matrix4x4 matRotateX = MakeRotateXMatrix(rotation_.x);
			Matrix4x4 matRotateY = MakeRotateYMatrix(rotation_.y);
			Matrix4x4 matRotateZ = MakeRotateZMatrix(rotation_.z);
			Matrix4x4 matRotate = Multiply(matRotateX, Multiply(matRotateY, matRotateZ));

			return Multiply(matScale, Multiply(matRotate, matTranslate));
		}
	}

	// ===== ワールド・ビュー・射影を掛けた行列を作る =====
	// ワールド、ビュー、プロジェクションを掛け合わせたWVP行列を算出
	MyMath::Matrix4x4 Primitive::MakeWVP(const Camera& camera) const {
		Matrix4x4 matWorld = MakeWorldMatrix(camera);
		return Multiply(matWorld, Multiply(camera.matView, camera.matProjection));
	}

	// ===== このフレームのインスタンスの値を書く =====
	// インスタンシングデータ（WVP行列や色）を更新・マッピング領域へ書き込み
	void Primitive::UpdateInstancingData(const Camera& camera) {
		// 今のフレームの複製に書く
		instancingData_ = instancing_.As<TransformationMatrix>();
		instancingData_[0].WVP = MakeWVP(camera);
		instancingData_[0].color = objectColor_ ? objectColor_->GetColor() : baseColor_;
	}

	// ===== 描く =====
	// プリミティブを描画します
	void Primitive::Draw(const Camera& camera) {
		// --- 今のフレームの値を書く ---
		UpdateMaterialData();
		UpdateInstancingData(camera);

		// --- パイプラインと形と値を積んで描く ---
		auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kParticle2D)
		);
		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kParticle2D, blendMode_)
		);

		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		commandList->IASetIndexBuffer(&indexBufferView_);

		commandList->SetGraphicsRootConstantBufferView(0, materialConstant_.GpuAddress());
		commandList->SetGraphicsRootDescriptorTable(1, instancing_.SrvGpu());

		D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle_);
		commandList->SetGraphicsRootDescriptorTable(2, textureHandle);

		commandList->DrawIndexedInstanced(indexCount_, kInstanceCount, 0, 0, 0);
	}
}