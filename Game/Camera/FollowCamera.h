#pragma once
#include "EwanEngine.h"
#include "Game/Character/InputCommand.h"

class Character;

/// <summary>
/// 追従カメラ。
/// </summary>
/// <remarks>
/// ロック対象が設定されている間は、カメラの向きを「自機→対象」に固定し、
/// 注視点を両者の間に寄せて2機とも画面に収めます（EXVSのカメラ）。
/// 対象が無い場合は右スティックで自由に回せる通常の追従カメラに戻ります。
/// </remarks>
class FollowCamera {
public:
	void Initialize(EwanEngine::Camera* camera);

	/// <summary>カメラが追いかける機体（自機）。</summary>
	void SetTarget(const Character* target) { target_ = target; }

	/// <summary>ロックオン対象。nullptr で自由カメラに戻ります。</summary>
	void SetLockTarget(const Character* lockTarget) { lockTarget_ = lockTarget; }

	void Update(const InputCommand& command);

	/// <summary>カメラの向き（ラジアン）。ロック中でない時の移動基準に使います。</summary>
	float GetYaw() const { return yaw_; }

	void DrawImGui();

private:
	EwanEngine::Camera* camera_ = nullptr;
	const Character* target_ = nullptr;
	const Character* lockTarget_ = nullptr;

	float yaw_ = 0.0f;
	float pitch_ = 0.22f;

	/// <summary>注視点。実際の自機座標に遅れて追従させて画面の揺れを抑える</summary>
	MyMath::Vector3 interpolatedTarget_ = { 0.0f, 0.0f, 0.0f };

	float distance_ = 42.0f;      ///< 注視点からの距離
	float heightOffset_ = 14.0f;  ///< 注視点を機体のどれだけ上に置くか
	float followRate_ = 0.18f;    ///< 注視点の追従率
	float rotateSpeed_ = 0.045f;  ///< 1フレームあたりの回転量（ラジアン）

	/// <summary>ロック時に対象の向きへ振り向く速さ</summary>
	float lockYawRate_ = 0.15f;
	/// <summary>注視点を対象側へどれだけ寄せるか（0で自機のみ、1で対象のみ）</summary>
	float lockFocusRate_ = 0.28f;
	/// <summary>注視点を寄せる距離の上限。遠い相手で自機が画面外に出ないようにする</summary>
	float lockFocusMaxOffset_ = 14.0f;

	static constexpr float kPitchMin = -0.5f;
	static constexpr float kPitchMax = 1.2f;
};
