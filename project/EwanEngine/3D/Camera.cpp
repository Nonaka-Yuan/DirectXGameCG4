#include "Camera.h"

#include <cassert>

#include "Base/GpuCheck.h"
#include "Base/GraphicsDevice.h"

namespace EwanEngine {
	//=============================================================================
	// 初期化
	//=============================================================================


	// ===== 最初の行列を作って写す =====
	void Camera::Initialize() {
		// 専用の定数バッファは持たない。GPU へはフレームごとのリングに写す（FrameConstant）
		// 初期行列の計算
		UpdateMatrix();
		// 行列の転送
		TransferMatrix();
	}

	//=============================================================================
	// 行列の計算
	//=============================================================================


	// ===== ビューと射影の両方を作り直す =====
	void Camera::UpdateMatrix() {
		UpdateViewMatrix();
		UpdateProjectionMatrix();
	}

	// ===== 位置と回転からビュー行列を作る =====
	void Camera::UpdateViewMatrix() {
		// カメラは通常スケールを適用しないので {1,1,1} を渡す
		MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };

		// カメラのワールド行列を計算
		MyMath::Matrix4x4 cameraTransform = MyMath::MakeAffineMatrix(scale, rotation_, translation_);

		// ビュー行列はカメラのワールド行列の逆行列
		matView = MyMath::Inverse(cameraTransform);
	}

	// ===== 透視投影の行列を作る =====
	void Camera::UpdateProjectionMatrix() {
		// 透視投影行列を計算
		matProjection = MyMath::MakePerspectiveFovMatrix(fovAngleY, aspectRatio, nearZ, farZ);
	}

	//=============================================================================
	// GPU へ写す
	//=============================================================================


	// ===== 行列と位置をこのフレームの定数に写す =====
	void Camera::TransferMatrix() {
		// 定数バッファに書き込み
		ConstBufferDataCamera& data = constant_.Value();
		data.view = matView;
		data.projection = matProjection;
		// カメラのワールド座標（平行移動成分）を書き込み
		data.cameraPos = translation_;
	}
}