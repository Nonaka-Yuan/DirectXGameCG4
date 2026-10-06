#include "Sprite.h"
#include "Graphics/TextureManager.h"
#include "Graphics/GraphicsPipeline.h"
#include "Math/MyMath.h"
#include <cassert>

using namespace MyMath;

namespace EwanEngine {
	std::unique_ptr<Sprite> Sprite::Create(uint32_t textureHandle, MyMath::Vector2 position) {
		// 1. メモリを確保
		std::unique_ptr<Sprite> sprite = std::make_unique<Sprite>();

		// 2. 初期化
		sprite->Initialize(textureHandle);

		// 3. 座標をセット
		sprite->SetPosition(position);

		return sprite;
	}

	void Sprite::Initialize(uint32_t textureHandle) {
		textureHandle_ = textureHandle;

		vertexCount_ = 4;
		indexCount_ = 6;

		DirectXCommon* dxCommon = DirectXCommon::GetInstance();

		// --- 1. 頂点リソースの作成 ---
		vertexResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(VertexData) * vertexCount_);

		// 頂点バッファビューの設定
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		// 頂点データの書き込み
		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));

		// 左下、左上、右下、右上の順（WinMainのロジックに合わせる）
		vertexData[0].position = { 0.0f, size_.y, 0.0f, 1.0f }; // 左下
		vertexData[0].texcoord = { 0.0f, 1.0f };

		vertexData[1].position = { 0.0f, 0.0f, 0.0f, 1.0f };   // 左上
		vertexData[1].texcoord = { 0.0f, 0.0f };

		vertexData[2].position = { size_.x, size_.y, 0.0f, 1.0f }; // 右下
		vertexData[2].texcoord = { 1.0f, 1.0f };

		vertexData[3].position = { size_.x, 0.0f, 0.0f, 1.0f };   // 右上
		vertexData[3].texcoord = { 1.0f, 0.0f };

		// --- 2. インデックスリソースの作成 ---
		indexResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(uint32_t) * indexCount_);

		indexBufferView.BufferLocation = indexResource->GetGPUVirtualAddress();
		indexBufferView.SizeInBytes = sizeof(uint32_t) * 6;
		indexBufferView.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* indexData = nullptr;
		indexResource->Map(0, nullptr, reinterpret_cast<void**>(&indexData));
		indexData[0] = 0; indexData[1] = 1; indexData[2] = 2; // 三角形1つ目
		indexData[3] = 1; indexData[4] = 3; indexData[5] = 2; // 三角形2つ目

		// --- 3. マテリアルリソースの作成 ---
		materialResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));

		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->time = 0.0f;
		materialData->uvTransform = MakeIdentity4x4();

		// --- 4. WVPリソースの作成 ---
		wvpResource = DirectXCommon::GetInstance()->CreateBufferResource(sizeof(TransformationMatrix));

		objectColor_ = std::make_unique<ObjectColor>();
		objectColor_->Initialize();
	}

	std::unique_ptr<Sprite> Sprite::CreateTriangle(uint32_t textureHandle, MyMath::Vector2 position) {
		std::unique_ptr<Sprite> sprite = std::make_unique<Sprite>();
		sprite->InitializeTriangle(textureHandle);
		sprite->SetPosition(position);
		return sprite;
	}

	void Sprite::InitializeTriangle(uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		vertexCount_ = 3; // 三角形なので頂点は3つ
		indexCount_ = 3;  // インデックスも3つ

		DirectXCommon* dxCommon = DirectXCommon::GetInstance();

		// 1. 頂点リソースの作成
		vertexResource = dxCommon->CreateBufferResource(sizeof(VertexData) * vertexCount_);
		vertexBufferView.BufferLocation = vertexResource->GetGPUVirtualAddress();
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		// 初期化時は仮データ
		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
		vertexResource->Unmap(0, nullptr);

		// 2. インデックスリソースの作成
		indexResource = dxCommon->CreateBufferResource(sizeof(uint32_t) * indexCount_);
		indexBufferView.BufferLocation = indexResource->GetGPUVirtualAddress();
		indexBufferView.SizeInBytes = sizeof(uint32_t) * indexCount_;
		indexBufferView.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* indexData = nullptr;
		indexResource->Map(0, nullptr, reinterpret_cast<void**>(&indexData));
		indexData[0] = 0; indexData[1] = 1; indexData[2] = 2; // 0, 1, 2番目の頂点を結ぶ
		indexResource->Unmap(0, nullptr);

		// 3. マテリアル・WVPの作成 (既存と同じ)
		materialResource = dxCommon->CreateBufferResource(sizeof(Material));
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->uvTransform = MyMath::MakeIdentity4x4();

		wvpResource = dxCommon->CreateBufferResource(sizeof(TransformationMatrix));
	}

	void Sprite::Update() {
		// 頂点はローカル座標のみにして、位置・回転・拡縮は行列側で表現する。
		// 以前は position_ を頂点に焼き込んでいたため、rotation_ と scale_ を
		// メンバとして持っているのに一切反映されていなかった
		UpdateVertexAndMaterial(/*useLocalOnlyPosition=*/true);

		TransformationMatrix* wvpData = nullptr;
		wvpResource->Map(0, nullptr, reinterpret_cast<void**>(&wvpData));

		// スクリーン座標系のSRT。回転はZ軸まわりのみ
		MyMath::Matrix4x4 screenTransform = MyMath::MakeAffineMatrix(
			MyMath::Vector3{ scale_.x, scale_.y, 1.0f },
			MyMath::Vector3{ 0.0f, 0.0f, rotation_ },
			MyMath::Vector3{ position_.x, position_.y, 0.0f });

		MyMath::Matrix4x4 projectionMatrix2D = MyMath::MakeOrthographicMatrix(0, 0, static_cast<float>(DirectXCommon::GetInstance()->GetWidth()), static_cast<float>(DirectXCommon::GetInstance()->GetHeight()), 0.0f, 1.0f);
		wvpData->WVP = MyMath::Multiply(screenTransform, projectionMatrix2D);
		wvpResource->Unmap(0, nullptr);
	}

	// ★追加：WorldTransform版
	void Sprite::Update(const WorldTransform& transform) {
		// 頂点はローカル座標のみ（position_は使わず、matWorld_側で平行移動する）
		UpdateVertexAndMaterial(/*useLocalOnlyPosition=*/true);

		TransformationMatrix* wvpData = nullptr;
		wvpResource->Map(0, nullptr, reinterpret_cast<void**>(&wvpData));
		MyMath::Matrix4x4 projectionMatrix2D = MyMath::MakeOrthographicMatrix(0, 0, static_cast<float>(DirectXCommon::GetInstance()->GetWidth()), static_cast<float>(DirectXCommon::GetInstance()->GetHeight()), 0.0f, 1.0f);
		// ★SRTはWorldTransform側（transform.matWorld_）にすべて反映済み
		wvpData->WVP = MyMath::Multiply(transform.matWorld_, projectionMatrix2D);
		wvpResource->Unmap(0, nullptr);
	}

	void Sprite::PreDraw() {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}

	void Sprite::PostDraw() {
		// 空でOK
	}

	void Sprite::Draw(uint32_t textureIndex) {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(GraphicsPipeline::GetInstance()->GetRootSignature(pipelineType_));
		commandList->SetPipelineState(GraphicsPipeline::GetInstance()->GetPipelineState(pipelineType_));

		Microsoft::WRL::ComPtr<ID3D12Device> device;
		commandList->GetDevice(IID_PPV_ARGS(&device));

		// 頂点・インデックスバッファのセット
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView);
		commandList->IASetIndexBuffer(&indexBufferView);

		// 定数バッファのセット
		commandList->SetGraphicsRootConstantBufferView(0, materialResource->GetGPUVirtualAddress());
		commandList->SetGraphicsRootConstantBufferView(1, wvpResource->GetGPUVirtualAddress());

		// テクスチャ（DescriptorTable）をセット
		// srvHeapから、textureIndex 番目のハンドルを取得してセット
		D3D12_GPU_DESCRIPTOR_HANDLE srvHandle = TextureManager::GetInstance()->GetSrvHandleGPU(textureIndex);

		commandList->SetGraphicsRootDescriptorTable(2, srvHandle);

		// 描画実行（6インデックス）
		commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
	}

	void Sprite::DrawWithHandle(D3D12_GPU_DESCRIPTOR_HANDLE srvHandle, uint32_t myTextureIndex) {
		auto commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(GraphicsPipeline::GetInstance()->GetRootSignature(pipelineType_));
		commandList->SetPipelineState(GraphicsPipeline::GetInstance()->GetPipelineState(pipelineType_));

		commandList->IASetVertexBuffers(0, 1, &vertexBufferView);
		commandList->IASetIndexBuffer(&indexBufferView);

		commandList->SetGraphicsRootConstantBufferView(0, materialResource->GetGPUVirtualAddress());
		commandList->SetGraphicsRootConstantBufferView(1, wvpResource->GetGPUVirtualAddress());

		commandList->SetGraphicsRootDescriptorTable(2, srvHandle);
		D3D12_GPU_DESCRIPTOR_HANDLE mySrvHandle = TextureManager::GetInstance()->GetSrvHandleGPU(myTextureIndex);
		// ↓ もし RootParameter[3] がテクスチャ用として定義されていなければ、ここで落ちます。
		commandList->SetGraphicsRootDescriptorTable(3, mySrvHandle);

		commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
	}

	void Sprite::SetColor(const EwanEngine::ObjectColor& objectColor) {
		if (!objectColor_) {
			objectColor_ = std::make_unique<ObjectColor>();
			objectColor_->Initialize();
		}
		objectColor_->SetColor(objectColor.GetColor());
	}

	void Sprite::SetColor(const MyMath::Vector4& color) {
		if (!objectColor_) {
			objectColor_ = std::make_unique<ObjectColor>();
			objectColor_->Initialize();
		}
		objectColor_->SetColor(color);
	}

	void Sprite::UpdateVertexAndMaterial(bool useLocalOnlyPosition) {
		// ==========================================
		//  頂点データ（位置とUV）の書き換え
		// ==========================================
		VertexData* vertexData = nullptr;
		vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));

		float left = (0.0f - anchorPoint_.x) * size_.x;
		float right = (1.0f - anchorPoint_.x) * size_.x;
		float top = (0.0f - anchorPoint_.y) * size_.y;
		float bottom = (1.0f - anchorPoint_.y) * size_.y;

		// useLocalOnlyPosition が true のときは position_ を足さない（matWorld_側で平行移動するため）
		float offsetX = useLocalOnlyPosition ? 0.0f : position_.x;
		float offsetY = useLocalOnlyPosition ? 0.0f : position_.y;

		if (vertexCount_ == 4) {
			vertexData[0].position = { offsetX + left,  offsetY + bottom, 0.0f, 1.0f };
			vertexData[0].texcoord = { texBase_.x,             texBase_.y + texSize_.y };
			vertexData[1].position = { offsetX + left,  offsetY + top,    0.0f, 1.0f };
			vertexData[1].texcoord = { texBase_.x,             texBase_.y };
			vertexData[2].position = { offsetX + right, offsetY + bottom, 0.0f, 1.0f };
			vertexData[2].texcoord = { texBase_.x + texSize_.x, texBase_.y + texSize_.y };
			vertexData[3].position = { offsetX + right, offsetY + top,    0.0f, 1.0f };
			vertexData[3].texcoord = { texBase_.x + texSize_.x, texBase_.y };
		} else if (vertexCount_ == 3) {
			float centerX = (0.5f - anchorPoint_.x) * size_.x;
			vertexData[0].position = { offsetX + left,    offsetY + bottom, 0.0f, 1.0f };
			vertexData[0].texcoord = { texBase_.x,               texBase_.y + texSize_.y };
			vertexData[1].position = { offsetX + centerX, offsetY + top,    0.0f, 1.0f };
			vertexData[1].texcoord = { texBase_.x + texSize_.x * 0.5f, texBase_.y };
			vertexData[2].position = { offsetX + right,   offsetY + bottom, 0.0f, 1.0f };
			vertexData[2].texcoord = { texBase_.x + texSize_.x,  texBase_.y + texSize_.y };
		}
		vertexResource->Unmap(0, nullptr);

		// ==========================================
		// マテリアル（色）の更新　※既存と同じ
		// ==========================================
		Material* materialData = nullptr;
		materialResource->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
		if (objectColor_) {
			materialData->color = objectColor_->GetColor();
		}

		materialData->uvTransform = MyMath::MakeAffineMatrix(
			MyMath::Vector3{ uvScale_.x, uvScale_.y, 1.0f },
			MyMath::Vector3{ 0.0f, 0.0f, uvRotation_ },
			MyMath::Vector3{ uvTranslate_.x, uvTranslate_.y, 0.0f }
		);

		materialData->time = time_;
		materialData->waveAmplitudeY = waveAmplitudeY_;
		materialData->waveFrequencyY = waveFrequencyY_;
		materialData->waveAmplitudeX = waveAmplitudeX_;
		materialData->waveFrequencyX = waveFrequencyX_;
		if (pipelineType_ == PipelineType::kWaveSprite) {
			float physicalTopY = position_.y + (0.0f - anchorPoint_.y) * size_.y;
			float waveMaxHeightPixels = waveAmplitudeY_ * 720.0f;
			waterTopY_ = physicalTopY + waveMaxHeightPixels;
			materialData->waterTopY = waterTopY_;
		} else {
			materialData->waterTopY = waterTopY_;
		}
		materialData->isReflection = isReflection_;
		materialResource->Unmap(0, nullptr);
	}
}