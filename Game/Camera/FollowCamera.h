#pragma once
#include "EwanEngine.h"
#include "Game/Character/InputCommand.h"

class Character;

/// <summary>
/// 追従カメラ。
/// </summary>
/// <remarks>
/// M0では「自機の背後に付いてくるだけ」の最小構成です。
/// M1でロックオンを入れたら、注視点を自機とロック対象の中間に置き、
/// yaw を自機→対象の向きに固定することで EXVS のカメラになります。
/// </remarks>
class FollowCamera {
public:
	void Initialize(EwanEngine::Camera* camera);

	void SetTarget(const Character* target) { target_ = target; }

	void Update(const InputCommand& command);

	/// <summary>移動入力の基準に使うカメラの向き（ラジアン）</summary>
	float GetYaw() const { return yaw_; }

	void DrawImGui();

private:
	EwanEngine::Camera* camera_ = nullptr;
	const Character* target_ = nullptr;

	float yaw_ = 0.0f;
	float pitch_ = 0.12f;

	/// <summary>注視点。実際の自機座標に遅れて追従させて画面の揺れを抑える</summary>
	MyMath::Vector3 interpolatedTarget_ = { 0.0f, 0.0f, 0.0f };

	float distance_ = 24.0f;      ///< 注視点からの距離
	float heightOffset_ = 5.0f;   ///< 注視点を機体のどれだけ上に置くか
	float followRate_ = 0.18f;    ///< 注視点の追従率
	float rotateSpeed_ = 0.045f;  ///< 1フレームあたりの回転量（ラジアン）

	static constexpr float kPitchMin = -0.5f;
	static constexpr float kPitchMax = 1.2f;
};
