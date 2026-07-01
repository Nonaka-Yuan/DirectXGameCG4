#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <type_traits> // static_assert用
#include  "EwanEngine\Math\MyMath.h"
#include "EwanEngine\Base\DirectXCommon.h"

namespace EwanEngine {
	// 定数バッファ用データ構造体
	struct ConstBufferDataCamera {
		MyMath::Matrix4x4 view;       // ワールド → ビュー変換行列
		MyMath::Matrix4x4 projection; // ビュー → プロジェクション変換行列
		MyMath::Vector3 cameraPos;    // カメラ座標（ワールド座標）
	};

	class Camera {
	public:
#pragma region ビュー行列の設定
		// X,Y,Z軸回りのローカル回転角
		MyMath::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };
		// ローカル座標
		MyMath::Vector3 translation_ = { 0.0f, 0.0f, -10.0f };
#pragma endregion

#pragma region 射影行列の設定
		// 垂直方向視野角
		float fovAngleY = 45.0f * 3.141592654f / 180.0f;
		// ビューポートのアスペクト比 (1280 / 720 = 16 / 9)
		float aspectRatio = 16.0f / 9.0f;
		// 深度限界（手前側）
		float nearZ = 0.1f;
		// 深度限界（奥側）
		float farZ = 1000.0f;
#pragma endregion

		// ビュー行列
		MyMath::Matrix4x4 matView;
		// 射影行列
		MyMath::Matrix4x4 matProjection;

		Camera() = default;
		~Camera() = default;

		// 初期化
		void Initialize();
		// 定数バッファ生成
		void CreateConstBuffer();
		// マッピングする
		void Map();
		// 行列を更新する (ViewとProjection両方)
		void UpdateMatrix();
		// ビュー行列を更新する
		void UpdateViewMatrix();
		// 射影行列を更新する
		void UpdateProjectionMatrix();
		// 行列を定数バッファに転送する
		void TransferMatrix();

		// 定数バッファの取得
		const Microsoft::WRL::ComPtr<ID3D12Resource>& GetConstBuffer() const { return constBuffer_; }

	private:
		// 定数バッファ
		Microsoft::WRL::ComPtr<ID3D12Resource> constBuffer_;
		// マッピング済みアドレス
		ConstBufferDataCamera* constMap = nullptr;

		// コピー禁止
		Camera(const Camera&) = delete;
		Camera& operator=(const Camera&) = delete;
	};

	static_assert(!std::is_copy_assignable_v<Camera>);
}