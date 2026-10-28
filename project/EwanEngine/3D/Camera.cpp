#include "Base/GpuCheck.h"
#include "Camera.h"
#include "Base/DirectXCommon.h"
#include <cassert>

namespace EwanEngine {
	void Camera::Initialize() {
		ID3D12Device* device = DirectXCommon::GetInstance()->GetDevice().Get();
		// 定数バッファの作成
		CreateConstBuffer();
		// マッピング
		Map();
		// 初期行列の計算
		UpdateMatrix();
		// 行列の転送
		TransferMatrix();
	}

	void Camera::CreateConstBuffer() {
		ID3D12Device* device = DirectXCommon::GetInstance()->GetDevice().Get();

		D3D12_HEAP_PROPERTIES uploadHeapProps{};
		uploadHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		// 256バイトアライメント
		resourceDesc.Width = (sizeof(ConstBufferDataCamera) + 255) & ~255;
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

	void Camera::Map() {
		// マップして書き込み用のアドレスを保持しておく
		HRESULT hr = constBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constMap));
		EW_CHECK_HR(hr);
	}

	void Camera::UpdateMatrix() {
		UpdateViewMatrix();
		UpdateProjectionMatrix();
	}

	void Camera::UpdateViewMatrix() {
		// カメラは通常スケールを適用しないので {1,1,1} を渡す
		MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };

		// カメラのワールド行列を計算
		MyMath::Matrix4x4 cameraTransform = MyMath::MakeAffineMatrix(scale, rotation_, translation_);

		// ビュー行列はカメラのワールド行列の逆行列
		matView = MyMath::Inverse(cameraTransform);
	}

	void Camera::UpdateProjectionMatrix() {
		// 透視投影行列を計算
		matProjection = MyMath::MakePerspectiveFovMatrix(fovAngleY, aspectRatio, nearZ, farZ);
	}

	void Camera::TransferMatrix() {
		// 定数バッファに書き込み
		constMap->view = matView;
		constMap->projection = matProjection;
		// カメラのワールド座標（平行移動成分）を書き込み
		constMap->cameraPos = translation_;
	}
}