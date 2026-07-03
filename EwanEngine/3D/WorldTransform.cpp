#include "WorldTransform.h"
#include "base/DirectXCommon.h"
#include <cassert>

namespace EwanEngine {
	void WorldTransform::Initialize() {
		ID3D12Device* device = DirectXCommon::GetInstance()->GetDevice().Get();
		// 1. 定数バッファの作成
		CreateConstBuffer();
		// 2. マッピング
		Map();
		// 3. 単位行列で初期化
		matWorld_ = MyMath::MakeIdentity4x4();
	}

	void WorldTransform::CreateConstBuffer() {
		ID3D12Device* device = DirectXCommon::GetInstance()->GetDevice().Get();

		D3D12_HEAP_PROPERTIES uploadHeapProps{};
		uploadHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		// 256バイトアライメント
		resourceDesc.Width = (sizeof(ConstBufferDataWorldTransform) + 255) & ~255;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		HRESULT hr = device->CreateCommittedResource(
			&uploadHeapProps, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&constBuffer_));
		assert(SUCCEEDED(hr));
	}

	void WorldTransform::Map() {
		// マップして書き込み用のアドレスを保持しておく
		HRESULT hr = constBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constMap_));
		assert(SUCCEEDED(hr));
	}

	void WorldTransform::UpdateMatrix() {
		// 1. アフィン変換行列の作成（SRT）
		matWorld_ = MyMath::MakeAffineMatrix(scale_, rotation_, translation_);

		// 2. 親が存在すれば、親のワールド行列を掛けて階層構造を反映する
		if (parent_) {
			matWorld_ = MyMath::Multiply(matWorld_, parent_->matWorld_);
		}
	}

	void WorldTransform::TransferMatrix() {
		TransferMatrix(matWorld_);
	}

	void WorldTransform::TransferMatrix(const MyMath::Matrix4x4& overrideWorldMatrix) {
		constMap_->matWorld = overrideWorldMatrix;

		MyMath::Matrix4x4 matInverse = MyMath::Inverse(overrideWorldMatrix);
		constMap_->matWorldInverseTranspose = MyMath::Transpose(matInverse);
	}
}