#pragma once
#include "EwanEngine.h"
#include <cmath>

/// <summary>カメラが z = 0 の面（ステージ）を映している範囲（ワールド座標）</summary>
struct CameraView {
	float left;
	float right;
	float bottom;
	float top;
};

/// <summary>
/// カメラが z = 0 の面を映すときの、画面の半分の幅・高さ（ワールド単位）。
/// カメラは真横（回転なし）を向いている前提。
/// </summary>
inline MyMath::Vector2 ViewHalfSize(const EwanEngine::Camera& camera) {
	const float halfHeight = -camera.translation_.z * std::tan(camera.fovAngleY * 0.5f);
	return { halfHeight * camera.aspectRatio, halfHeight };
}

inline CameraView GetCameraView(const EwanEngine::Camera& camera) {
	const MyMath::Vector2 half = ViewHalfSize(camera);
	return {
		camera.translation_.x - half.x,
		camera.translation_.x + half.x,
		camera.translation_.y - half.y,
		camera.translation_.y + half.y,
	};
}
