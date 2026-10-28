#include "Base/GpuCheck.h"
#include "Camera.h"
#include "Base/DirectXCommon.h"
#include <cassert>

namespace EwanEngine {
	void Camera::Initialize() {
		// 専用の定数バッファは持たない。GPU へはフレームごとのリングに写す（FrameConstant）
		// 初期行列の計算
		UpdateMatrix();
		// 行列の転送
		TransferMatrix();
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
		ConstBufferDataCamera& data = constant_.Value();
		data.view = matView;
		data.projection = matProjection;
		// カメラのワールド座標（平行移動成分）を書き込み
		data.cameraPos = translation_;
	}
}