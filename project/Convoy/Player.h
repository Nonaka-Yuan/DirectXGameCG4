#pragma once
#include "EwanEngine.h"
#include <memory>

/// <summary>
/// プレイヤー。左右（A/D・矢印キー・パッドの左スティック）に動く。
/// </summary>
class Player {
	enum Mode {
		kHumanoid,
		kVehicle,
	};

public:
	void Initialize();

	void Update();

	void Draw(const EwanEngine::Camera& camera);

	void DrawImGui();

private:
	/// <summary>左右の入力を -1（左）〜 +1（右）で返す。キーボードとパッドは大きいほうを採る</summary>
	float ReadMoveInput() const;

	/// <summary>ジャンプのボタン（スペース・パッドのA）を押した瞬間か</summary>
	bool IsJumpTriggered() const;
	/// <summary>ジャンプのボタンを押し続けているか</summary>
	bool IsJumpHeld() const;

	/// <summary>変形する/// </summary>
	void Transform();

	void ReflectTransformation();

	EwanEngine::WorldTransform transform_;
	std::unique_ptr<EwanEngine::Model> model_;

	/// <summary>今の横方向の速さ（1フレームあたり）。60Hz固定なのでフレーム数で考えてよい</summary>
	float velocityX_ = 0.0f;
	/// <summary>今の縦方向の速さ（1フレームあたり、上が正）</summary>
	float velocityY_ = 0.0f;
	/// <summary>地面に立っているか。ジャンプできるのは立っているときだけ</summary>
	bool isGrounded_ = true;
	/// <summary>地面の高さ（Y）。開始位置の高さをそのまま使う</summary>
	float groundY_ = 1.0f;

	/// <summary>最高速度（1フレームあたり）</summary>
	float maxSpeed_ = 0.20f;
	/// <summary>入力があるときに速度を目標へ近づける量（1フレームあたり）。大きいほどキビキビ動く</summary>
	float acceleration_ = 0.02f;
	/// <summary>入力が無いときに止まる量（1フレームあたり）</summary>
	float deceleration_ = 0.03f;
	/// <summary>動ける範囲。X が ±この値まで</summary>
	float limitX_ = 3.0f;
	/// <summary>ジャンプの初速（1フレームあたり）。大きいほど高く跳ぶ</summary>
	float jumpSpeed_ = 0.35f;
	/// <summary>重力（1フレームあたり）。大きいほど速く落ちる</summary>
	float gravity_ = 0.02f;
	/// <summary>上昇中にボタンを離したときの重力の倍率。大きいほど、早く離すと低いジャンプになる</summary>
	float jumpCutGravityScale_ = 3.0f;
	/// <summary>落下速度の上限（1フレームあたり）。突き抜け防止</summary>
	float maxFallSpeed_ = 0.6f;

	/// <summary>スティックの遊び（0〜1）。これ未満の傾きは無視する</summary>
	float stickDeadZone_ = 0.2f;

	Mode mode_ = kHumanoid;
};
