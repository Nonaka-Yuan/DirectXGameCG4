#pragma once
#include "Math/MyMath.h"

namespace EwanEngine {

	/// <summary>
	/// レベルエディットやオブジェクト配置、各種エフェクトのデバッグ確認を目的とし、
	/// マウス・キーボード双方から直感的に操作可能なフリーアングル・ビューカメラクラス。
	/// </summary>
	class DebugCamera {
	public:
		/// <summary>
		/// カメラの初期姿勢、注視ターゲットを考慮した初期位置、および初期プロジェクション行列のセットアップを行います。
		/// </summary>
		void Initialize();

		/// <summary>
		/// マウスの移動量、各種ショートカットキーの入力状態からカメラの累積回転角とトランスレーションを更新し、
		/// 新しいビュー行列を計算します。また、ウィンドウサイズに変更があれば射影行列を自動追従させます。
		/// </summary>
		void Update();

		/// <summary>
		/// 最新のウィンドウ解像度（アスペクト比）を取得し、パースペクティブ射影行列を再計算・更新します。
		/// </summary>
		void UpdateProjection();

		// 行列を取得するためのGetter
		const MyMath::Matrix4x4& GetViewMatrix() const { return viewMatrix_; }
		const MyMath::Matrix4x4& GetProjectionMatrix() const { return projectionMatrix_; }

	private:
		// 回転行列(毎フレーム pitch_/yaw_/roll_ から再構築する。積み重ねによるロール方向のドリフトを防ぐため)
		MyMath::Matrix4x4 matRot_;

		// 累積回転角（オイラー角の直接蓄積により、ジンバルロックやクォータニオン誤差の蓄積を回避）
		float pitch_ = 0.0f; // X軸回転(マウス上下 / 上下矢印キー)
		float yaw_ = 0.0f;   // Y軸回転(マウス左右 / 左右矢印キー)
		float roll_ = 0.0f;  // Z軸回転(Shift+左右矢印キーのみで操作。マウスでは変化しない)

		// カメラのローカル平行移動座標
		MyMath::Vector3 translation_ = { 0.0f, 0.0f, -50.0f };

		// ビュー変換行列
		MyMath::Matrix4x4 viewMatrix_ = MyMath::MakeIdentity4x4();

		// 射影（プロジェクション）変換行列
		MyMath::Matrix4x4 projectionMatrix_ = MyMath::MakeIdentity4x4();
	};
} // namespace EwanEngine