#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>

/// <summary>
/// プレイヤー。左右（A/D・矢印キー・パッドの左スティック）に動く。
/// </summary>
class Player {
	enum Mode {
		kHumanoid,
		kVehicle,
	};

	/// <summary>人型が撃つ弾。まっすぐ横に飛び、時間か数の上限で消える</summary>
	struct Bullet {
		EwanEngine::WorldTransform transform;
		/// <summary>1フレームあたりの横の速さ（向きの符号つき）</summary>
		float velocityX = 0.0f;
		/// <summary>残りフレーム数。0 のとき未使用（撃てる枠）</summary>
		int lifeTimer = 0;
	};

	/// <summary>同時に画面に出せる弾の数（ロックマン方式。撃ち切ると、消えるまで撃てない）</summary>
	static constexpr int kMaxBullets = 3;

public:
	void Initialize();

	void Update();

	void Draw(const EwanEngine::Camera& camera);

	void DrawImGui();

private:
	/// <summary>左右の入力を -1（左）〜 +1（右）で返す。キーボードとパッドは大きいほうを採る</summary>
	float ReadMoveInput() const;

	/// <summary>ジャンプのボタン（W・パッドのA）を押した瞬間か</summary>
	bool IsJumpTriggered() const;
	/// <summary>ジャンプのボタンを押し続けているか</summary>
	bool IsJumpHeld() const;

	/// <summary>変形のボタン（スペース・パッドのX）を押した瞬間か</summary>
	bool IsTransformTriggered() const;

	/// <summary>射撃のボタン（J・パッドのB）を押した瞬間か。乗り物形態では突進のボタンになる</summary>
	bool IsShootTriggered() const;

	/// <summary>弾を1発撃つ。出せる枠が無ければ何もしない</summary>
	void Shoot();

	/// <summary>弾を動かし、寿命が尽きたものを消す</summary>
	void UpdateBullets();

	/// <summary>突進を始める</summary>
	void StartRush();

	/// <summary>人型と乗り物を切り替える</summary>
	void Transform();

	/// <summary>今の形（mode_）を見た目（スケール）に反映する</summary>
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

	/// <summary>乗り物形態の最高速度の倍率（人型に対して）</summary>
	float vehicleSpeedScale_ = 1.5f;

	std::unique_ptr<EwanEngine::Model> bulletModel_;
	std::array<Bullet, kMaxBullets> bullets_;
	/// <summary>弾の速さ（1フレームあたり）。ロックマンのバスターのように、人より十分速い</summary>
	float bulletSpeed_ = 0.5f;
	/// <summary>弾が飛ぶフレーム数。速さ×これ＝射程</summary>
	int bulletLifeFrames_ = 40;
	/// <summary>弾の大きさ（球の直径）</summary>
	float bulletScale_ = 0.25f;
	/// <summary>弾が出る位置。体の中心から横へどれだけ離すか</summary>
	float muzzleOffsetX_ = 1.0f;
	/// <summary>弾が出る位置。体の中心から上へどれだけ離すか</summary>
	float muzzleOffsetY_ = 0.2f;

	/// <summary>向き。-1（左）か +1（右）。入力があったときに更新し、突進の方向に使う</summary>
	float facing_ = 1.0f;
	/// <summary>突進の速さ（1フレームあたり）</summary>
	float rushSpeed_ = 0.5f;
	/// <summary>突進が続くフレーム数。この間は無敵</summary>
	int rushFrames_ = 20;
	/// <summary>突進が終わってから次の突進ができるまでのフレーム数</summary>
	int rushCooldownFrames_ = 40;
	/// <summary>突進の残りフレーム数。0 より大きい間が突進中</summary>
	int rushTimer_ = 0;
	/// <summary>突進のクールタイムの残りフレーム数</summary>
	int rushCooldownTimer_ = 0;
	/// <summary>無敵か。突進中だけ true。敵との当たり判定を作るときはこれを見て、ダメージを無視する</summary>
	bool isInvincible_ = false;

	Mode mode_ = kHumanoid;
};
