#include "Base/GpuCheck.h"
#include "WorldTransform.h"
#include "base/DirectXCommon.h"
#include <cassert>

namespace EwanEngine {
	// 初期化
	void WorldTransform::Initialize() {
		// 1. 定数バッファの作成
		CreateConstBuffer();
		// 2. マッピング
		Map();
		// 3. 単位行列で初期化
		matWorld_ = MyMath::MakeIdentity4x4();
	}

	// 定数バッファ生成
	void WorldTransform::CreateConstBuffer() {
		// シングルトンからDeviceを安全に取得
		ID3D12Device* device = DirectXCommon::GetInstance()->GetDevice().Get();

		D3D12_HEAP_PROPERTIES uploadHeapProps{};
		uploadHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		// 256バイトアライメントの計算規則に則ってサイズを設定
		resourceDesc.Width = (sizeof(ConstBufferDataWorldTransform) + 255) & ~255;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		HRESULT hr = device->CreateCommittedResource(
			&uploadHeapProps, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&constBuffer_));
		EW_CHECK_HR(hr);
	}

	// マッピングの確立
	void WorldTransform::Map() {
		// 常時マッピングを行い、CPUから高速にアクセスできる書き込みアドレスポインタを固定
		HRESULT hr = constBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constMap_));
		EW_CHECK_HR(hr);
	}

	// SRTおよび親子関係の行列計算
	void WorldTransform::UpdateMatrix() {
		// 1. アフィン変換行列の作成（Scale -> Rotate -> Translate）
		matWorld_ = MyMath::MakeAffineMatrix(scale_, rotation_, translation_);

		// 2. 親が存在すれば、親のワールド行列を掛けて階層構造を反映する
		if (parent_) {
			matWorld_ = MyMath::Multiply(matWorld_, parent_->matWorld_);
		}
	}

	// 標準転送
	void WorldTransform::TransferMatrix() {
		TransferMatrix(matWorld_);
	}

	// 行列のGPU転送処理の実体
	void WorldTransform::TransferMatrix(const MyMath::Matrix4x4& overrideWorldMatrix) {
		// ワールド変換行列の書き込み
		constMap_->matWorld = overrideWorldMatrix;

		// ライティング計算（法線の変換）でスケール歪みを防ぐため、逆行列を転置して転送
		MyMath::Matrix4x4 matInverse = MyMath::Inverse(overrideWorldMatrix);
		constMap_->matWorldInverseTranspose = MyMath::Transpose(matInverse);
	}
}