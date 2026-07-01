#pragma once
#include "EwanEngine\Math\MyMath.h"

namespace EwanEngine {
	class DebugCamera {
	public:
		void Initialize();

		void Update();

		// 行列を取得するためのGetter
		const MyMath::Matrix4x4& GetViewMatrix() const { return viewMatrix_; }
		const MyMath::Matrix4x4& GetProjectionMatrix() const { return projectionMatrix_; }

	private:
		// 回転行列(毎フレーム pitch_/yaw_/roll_ から再構築する。積み重ねによるロール方向のドリフトを防ぐため)
		MyMath::Matrix4x4 matRot_;

		// 累積回転角
		float pitch_ = 0.0f; // X軸回転(マウス上下 / 上下矢印キー)
		float yaw_ = 0.0f;   // Y軸回転(マウス左右 / 左右矢印キー)
		float roll_ = 0.0f;  // Z軸回転(Shift+左右矢印キーのみで操作。マウスでは変化しない)

		// ローカル座標
		MyMath::Vector3 translation_ = { 0.0f, 0.0f, -50.0f };

		// ビュー行列
		MyMath::Matrix4x4 viewMatrix_ = MyMath::MakeIdentity4x4();

		// 射影行列
		MyMath::Matrix4x4 projectionMatrix_ = MyMath::MakeIdentity4x4();
	};
} // namespace EwanEngine