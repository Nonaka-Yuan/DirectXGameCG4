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

	/// <summary>
	/// 向きと注視点を初期状態へ戻します（やり直し用）。
	/// </summary>
	/// <remarks>
	/// **自機を戻した後に呼んでください。** 注視点は今の自機の位置へ直接置きます。
	/// 前の戦闘の注視点から補間されると、やり直した直後にカメラが流れて見えます。
	/// </remarks>
	void Reset();

	/// <summary>カメラの向き（ラジアン）。ロック中でない時の移動基準に使います。</summary>
	float GetYaw() const { return yaw_; }

	void DrawImGui();

private:
	EwanEngine::Camera* camera_ = nullptr;
	const Character* target_ = nullptr;
	const Character* lockTarget_ = nullptr;

	/// <summary>今の引き距離から、地面へ潜らない見上げ角の下限を出します。</summary>
	float GetMinPitch(float backDistance) const;

	float yaw_ = 0.0f;
	float pitch_ = kDefaultPitch;

	/// <summary>注視点。実際の自機座標に遅れて追従させて画面の揺れを抑える</summary>
	MyMath::Vector3 interpolatedTarget_ = { 0.0f, 0.0f, 0.0f };

	/// <summary>
	/// カメラを引く距離。
	/// </summary>
	/// <remarks>
	/// `keepPlayerDistance_` が有効なあいだは**自機からの距離**です（無効なら注視点から）。
	/// 以前は注視点からの距離30でしたが、注視点が相手側へ最大14寄るので、
	/// 実際の自機との距離は16〜30のあいだで動いていました。その近い側に合わせてあります。
	/// </remarks>
	float distance_ = 17.0f;
	float heightOffset_ = 2.4f;  ///< 注視点を機体のどれだけ上に置くか
	float followRate_ = 0.18f;    ///< 注視点の追従率
	float rotateSpeed_ = 0.045f;  ///< 1フレームあたりの回転量（ラジアン）

	/// <summary>ロック時に対象の向きへ振り向く速さ</summary>
	float lockYawRate_ = 0.15f;
	/// <summary>注視点を対象側へどれだけ寄せるか（0で自機のみ、1で対象のみ）</summary>
	float lockFocusRate_ = 0.28f;
	/// <summary>注視点を寄せる距離の上限。遠い相手で自機が画面外に出ないようにする</summary>
	float lockFocusMaxOffset_ = 14.0f;

	/// <summary>
	/// 相手がこれより近いあいだは向きを更新しない（水平距離）。
	/// </summary>
	/// <remarks>
	/// 重なるほど近づくと、わずかな座標の差で「自機→対象」の向きが半回転して
	/// カメラが振り回されます。機体同士の押し合いが本命の対策で、これは保険です。
	/// </remarks>
	float lockYawMinDistance_ = 2.0f;

	/// <summary>
	/// 自機からカメラまでの距離を一定に保つか。
	/// </summary>
	/// <remarks>
	/// 注視点は「対象側へ寄せた点」で、しかも自機に遅れて追従します。そのまま
	/// 注視点の後ろにカメラを置くと、**相手に近づくほど・速く動くほど自機が奥へ下がり**、
	/// 画面内での大きさが動くたびに変わってしまいます。
	/// 寄せたぶんと遅れたぶんを足し引きして、自機との距離を `distance_` に固定します。
	///
	/// 注視点の遅れが打ち消されるのは**奥行き方向だけ**です。横と上下の遅れは
	/// 残るので、細かい揺れを吸収する役目はそのまま残ります。
	/// </remarks>
	bool keepPlayerDistance_ = true;

	/// <summary>開始時の見下ろし角。`Reset` でもここへ戻します</summary>
	static constexpr float kDefaultPitch = 0.22f;

	static constexpr float kPitchMin = -0.5f;
	static constexpr float kPitchMax = 1.2f;

	/// <summary>
	/// カメラをこれより低いところへ下ろさない（ワールドY。地面は0）。
	/// </summary>
	/// <remarks>
	/// **見上げ角の下限はここから毎フレーム計算します。** `kPitchMin` を固定値で
	/// 決め打つと、地上では地面へ潜って床が消え（潜った先から見上げると空しか映りません）、
	/// 空中では逆に上を向けなくなります。
	/// 注視点の高さと引き距離から「潜らない角度」を出せば、
	/// 高く飛んでいるあいだだけ自然に上を向けます。
	/// </remarks>
	static constexpr float kMinCameraHeight = 1.5f;
	/// <summary>補正でカメラが自機にめり込まないための下限</summary>
	static constexpr float kMinBackDistance = 5.0f;
};
