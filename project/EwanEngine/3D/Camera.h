#pragma once
#include "Math/MyMath.h"
#include <d3d12.h>
#include <wrl.h>
#include <type_traits>
#include <numbers>

namespace EwanEngine {
	/// <summary>
	/// GPUに送信するカメラの定数バッファ用データ構造体。
	/// </summary>
	struct ConstBufferDataCamera {
		MyMath::Matrix4x4 view;       // ワールド → ビュー変換行列
		MyMath::Matrix4x4 projection; // ビュー → プロジェクション変換行列
		MyMath::Vector3 cameraPos;    // カメラ座標（ワールド座標）
	};

	/// <summary>
	/// 3D空間の描画に使用するカメラクラス。
	/// ビュー行列および透視投影行列の計算と、GPU(定数バッファ)へのデータ転送を管理します。
	/// コピーは禁止されています。
	/// </summary>
	class Camera {
	public:
#pragma region ビュー行列の設定
		/// <summary>
		/// カメラのX, Y, Z軸回りのローカル回転角（ラジアン）
		/// </summary>
		MyMath::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };

		/// <summary>
		/// カメラのローカル座標（ワールド空間における位置）
		/// </summary>
		MyMath::Vector3 translation_ = { 0.0f, 0.0f, -10.0f };
#pragma endregion

#pragma region 射影行列の設定
		/// <summary>
		/// 垂直方向の視野角（ラジアン）
		/// </summary>
		float fovAngleY = 45.0f * std::numbers::pi_v<float> / 180.0f;

		/// <summary>
		/// ビューポートのアスペクト比（デフォルトは 1280 / 720 = 16 / 9）
		/// </summary>
		float aspectRatio = 16.0f / 9.0f;

		/// <summary>
		/// 描画の深度限界（手前側）
		/// </summary>
		float nearZ = 0.1f;

		/// <summary>
		/// 描画の深度限界（奥側）
		/// </summary>
		float farZ = 1000.0f;
#pragma endregion

		/// <summary>
		/// 計算済みのビュー行列
		/// </summary>
		MyMath::Matrix4x4 matView;

		/// <summary>
		/// 計算済みの射影行列
		/// </summary>
		MyMath::Matrix4x4 matProjection;

		Camera() = default;
		~Camera() = default;

		/// <summary>
		/// カメラの初期化処理を行います。
		/// 定数バッファの生成、マッピング、初期行列の計算および転送を一括して実行します。
		/// </summary>
		void Initialize();

		/// <summary>
		/// カメラのデータ転送用定数バッファ（256バイトアライメント）を生成します。
		/// </summary>
		void CreateConstBuffer();

		/// <summary>
		/// 定数バッファをマッピングし、書き込み用のアドレスを保持します。
		/// </summary>
		void Map();

		/// <summary>
		/// ビュー行列と射影行列の両方を最新のパラメータで更新します。
		/// </summary>
		void UpdateMatrix();

		/// <summary>
		/// カメラの平行移動と回転からワールド行列を計算し、その逆行列をビュー行列として更新します。
		/// （カメラにはスケール {1, 1, 1} が適用されます）
		/// </summary>
		void UpdateViewMatrix();

		/// <summary>
		/// 視野角、アスペクト比、ニア・ファークリップに基づいて透視投影行列を更新します。
		/// </summary>
		void UpdateProjectionMatrix();

		/// <summary>
		/// 計算済みのビュー行列、射影行列、およびカメラのワールド座標を定数バッファへ転送します。
		/// </summary>
		void TransferMatrix();

		/// <summary>
		/// 確保されている定数バッファのリソースを取得します。
		/// </summary>
		/// <returns>定数バッファを管理するComPtrへの定数参照</returns>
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