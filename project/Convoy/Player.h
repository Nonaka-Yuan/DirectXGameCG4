#pragma once
#include "EwanEngine.h"
#include "PlayerBullet.h"
#include <array>
#include <memory>

class Stage;

/// <summary>
/// プレイヤー。左右（A/D・矢印キー・パッドの左スティック）に動く。
/// </summary>
class Player {
	enum Mode {
		kHumanoid,
		kVehicle,
	};

public:
	/// <summary>同時に画面に出せる弾の数（ロックマン方式。撃ち切ると、消えるまで撃てない）</summary>
	static constexpr int kMaxBullets = 3;

	void Initialize();

	void Update(const Stage& stage);

	void Draw(const EwanEngine::Camera& camera);

	/// <summary>
	/// 見た目（モデルとアニメーション）を今の状態に合わせて進める。
	/// Update とカメラの更新のあと、ゲームの更新1回につき1回呼ぶ（アニメーションは1回につき 1/60 秒進む）
	/// </summary>
	void UpdateAnimation(const EwanEngine::Camera& camera);

	void DrawImGui();

	/// <summary>足元を position に置き直し、動きを止める。開始時・落下時・エディタから戻ったときに使う</summary>
	void Respawn(const MyMath::Vector2& position);

	/// <summary>足元の中心</summary>
	const MyMath::Vector2& GetPosition() const { return position_; }
	/// <summary>体の中心（足元 + 半分の高さ）</summary>
	MyMath::Vector2 GetCenter() const { return { position_.x, position_.y + GetHalfSize().y }; }
	/// <summary>今の形の当たりの大きさ（半分）</summary>
	const MyMath::Vector2& GetHalfSize() const { return GetHalfSize(mode_); }
	bool IsGrounded() const { return isGrounded_; }
	/// <summary>-1（左）か +1（右）</summary>
	float GetFacing() const { return facing_; }

	/// <summary>突進中か。突進中に敵に触れると、こちらが攻撃になる</summary>
	bool IsRushing() const { return rushTimer_ > 0; }
	/// <summary>ダメージを受けないか（突進中・やられた直後の無敵時間・突進で弾き返された直後）</summary>
	bool IsInvincible() const { return isInvincible_ || damageInvincibleTimer_ > 0 || bounceGraceTimer_ > 0; }
	/// <summary>乗り物形態か（ボスが乗り物に効く攻撃を選ぶのに使う）</summary>
	bool IsVehicle() const { return mode_ == kVehicle; }

	/// <summary>
	/// 突進が倒しきれない相手に当たったとき。突進をやめて sourceX と反対側へ弾き返される（ダメージは受けない）。
	/// 弾き返されたあと少しのあいだは、相手に触れていてもダメージを受けない
	/// </summary>
	void BounceFromRush(float sourceX);

	/// <summary>
	/// ダメージを受ける。sourceX（当てたものの位置）と反対側へ弾かれ、少しのあいだ無敵になる。
	/// 無敵中は何もせず false を返す
	/// </summary>
	bool TakeDamage(int damage, float sourceX);

	/// <summary>やられたか（体力が尽きた・穴に落ちた）。シーンがこれを見てステージをやり直す</summary>
	bool IsDefeated() const { return isDefeated_; }
	int GetHp() const { return hp_; }
	int GetMaxHp() const { return maxHp_; }

	/// <summary>弾。敵との当たり判定で使う（当たったら Deactivate する）</summary>
	std::array<PlayerBullet, kMaxBullets>& GetBullets() { return bullets_; }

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

	/// <summary>弾を出す位置。左腕のブラスターの砲身の先（モデルの姿勢から）。取れなければ体の中心の前</summary>
	MyMath::Vector3 GetMuzzlePosition() const;

	/// <summary>突進を始める</summary>
	void StartRush();

	/// <summary>
	/// 人型と乗り物を切り替える。切り替えた後の大きさがブロックに埋まるなら切り替えない
	/// （乗り物で低い通路にいるときに人型に戻ると天井に埋まるので）
	/// </summary>
	void TryTransform(const Stage& stage);

	/// <summary>今の状態（形・地上か・速さ・突進）に合うクリップを選んで流す。変形のクリップを流している間は何もしない</summary>
	void SelectAnimation();

	/// <summary>形ごとの当たりの大きさ（半分）</summary>
	const MyMath::Vector2& GetHalfSize(Mode mode) const { return mode == kHumanoid ? humanoidHalfSize_ : vehicleHalfSize_; }

	/// <summary>位置と形を見た目（transform_）に反映する</summary>
	void UpdateTransform();

	/// <summary>モデル（resources/convoy/convoy.glb）の置き場所。足元・向き・大きさを合わせる</summary>
	EwanEngine::WorldTransform transform_;
	std::unique_ptr<EwanEngine::Model> model_;

	// --- 見た目（モデル） ---
	/// <summary>モデルの大きさ。モデルのロボットの高さ（約 3.45）を、人型の当たりの高さ 3.0 に合わせる</summary>
	float modelScale_ = 0.87f;
	/// <summary>モデルの原点から足元までの高さ（モデルの単位）。足元がちょうど床に来るように持ち上げる</summary>
	float modelFootOffset_ = 0.45f;
	/// <summary>右を向くときのモデルの回転（度）。左を向くときは逆。モデルは奥（+Z）を向いて作られている</summary>
	float modelYawRightDegrees_ = 90.0f;
	/// <summary>変形のクリップの再生速度。元は約2秒あるので、ゲームの変形（一瞬）に合わせて速くする</summary>
	float transformAnimSpeed_ = 4.0f;
	/// <summary>ジャンプのクリップの再生速度（元は約1.6秒、ゲームのジャンプは約0.6秒）</summary>
	float jumpAnimSpeed_ = 2.0f;
	/// <summary>走る・車で走るクリップの、最高速度のときの再生速度（遅いほどゆっくり流す）</summary>
	float runAnimSpeed_ = 1.2f;
	float driveAnimSpeed_ = 1.0f;
	/// <summary>突進中の車のクリップの再生速度</summary>
	float rushAnimSpeed_ = 2.5f;
	/// <summary>これより遅ければ止まっている姿勢にする</summary>
	float moveAnimThreshold_ = 0.02f;
	/// <summary>撃ったあと、左腕を構えた形のままにするフレーム数（ジャンプ中に撃ったとき）</summary>
	int blasterHoldFrames_ = 40;
	int blasterTimer_ = 0;
	/// <summary>変形のクリップを流している最中か（終わるまで他のクリップに替えない）</summary>
	bool isTransformAnimPlaying_ = false;

	/// <summary>当たりの四角を楕円で見せる（調整用。モデルの代わりに描く）</summary>
	bool showHitbox_ = false;
	EwanEngine::WorldTransform hitboxTransform_;
	std::unique_ptr<EwanEngine::Model> hitboxModel_;

	/// <summary>足元の中心。当たり判定はこれと GetHalfSize() で決まる四角</summary>
	MyMath::Vector2 position_ = { 0.0f, 0.0f };

	/// <summary>今の横方向の速さ（1フレームあたり）。60Hz固定なのでフレーム数で考えてよい</summary>
	float velocityX_ = 0.0f;
	/// <summary>今の縦方向の速さ（1フレームあたり、上が正）</summary>
	float velocityY_ = 0.0f;
	/// <summary>地面に立っているか。ジャンプできるのは立っているときだけ</summary>
	bool isGrounded_ = false;

	/// <summary>人型の当たりの大きさ（半分）。1マス=2 に対して、幅は1マス弱・高さ1.5マス</summary>
	MyMath::Vector2 humanoidHalfSize_ = { 0.8f, 1.5f };
	/// <summary>乗り物の当たりの大きさ（半分）。高さを1マス未満にして、1マスの隙間をくぐれるように</summary>
	MyMath::Vector2 vehicleHalfSize_ = { 1.4f, 0.9f };

	/// <summary>最高速度（1フレームあたり）</summary>
	float maxSpeed_ = 0.20f;
	/// <summary>入力があるときに速度を目標へ近づける量（1フレームあたり）。大きいほどキビキビ動く</summary>
	float acceleration_ = 0.02f;
	/// <summary>入力が無いときに止まる量（1フレームあたり）</summary>
	float deceleration_ = 0.03f;
	/// <summary>ジャンプの初速（1フレームあたり）。大きいほど高く跳ぶ</summary>
	float jumpSpeed_ = 0.505f;
	/// <summary>重力（1フレームあたり）。大きいほど速く落ちる</summary>
	float gravity_ = 0.02f;
	/// <summary>上昇中にボタンを離したときの重力の倍率。大きいほど、早く離すと低いジャンプになる</summary>
	float jumpCutGravityScale_ = 3.0f;
	/// <summary>落下速度の上限（1フレームあたり）。1マス（2）より十分小さくして、床のすり抜けを防ぐ</summary>
	float maxFallSpeed_ = 0.6f;
	/// <summary>ステージの下端からこれだけ落ちたら、開始位置に戻す（穴に落ちたときの仮の処理）</summary>
	float fallLimit_ = 10.0f;

	/// <summary>スティックの遊び（0〜1）。これ未満の傾きは無視する</summary>
	float stickDeadZone_ = 0.2f;

	/// <summary>乗り物形態の最高速度の倍率（人型に対して）</summary>
	float vehicleSpeedScale_ = 1.5f;

	/// <summary>弾の見た目（エネルギー弾）。全弾で共有する。芯はライティング無し、光は加算合成</summary>
	std::unique_ptr<EwanEngine::Model> bulletCoreModel_;
	std::unique_ptr<EwanEngine::Model> bulletGlowModel_;
	EwanEngine::ObjectColor bulletCoreColor_;
	EwanEngine::ObjectColor bulletGlowColor_;
	EwanEngine::ObjectColor bulletHaloColor_;
	std::array<EwanEngine::ObjectColor, PlayerBullet::kTrailCount> bulletTrailColors_;
	PlayerBulletLook bulletLook_;
	/// <summary>弾の色。芯・内側の光・外側のにじみ・残像（先頭。後ろほど薄くなる）。光はアルファで濃さが決まる</summary>
	MyMath::Vector4 bulletCoreColorValue_ = { 0.85f, 0.97f, 1.0f, 1.0f };
	MyMath::Vector4 bulletGlowColorValue_ = { 0.2f, 0.6f, 1.0f, 0.9f };
	MyMath::Vector4 bulletHaloColorValue_ = { 0.1f, 0.35f, 1.0f, 0.35f };
	MyMath::Vector4 bulletTrailColorValue_ = { 0.2f, 0.55f, 1.0f, 0.5f };
	/// <summary>色の値を ObjectColor に送る（ImGui で変えたときも）</summary>
	void ApplyBulletColors();
	std::array<PlayerBullet, kMaxBullets> bullets_;
	/// <summary>弾の速さ（1フレームあたり）。ロックマンのバスターのように、人より十分速い</summary>
	float bulletSpeed_ = 0.5f;
	/// <summary>弾が飛ぶフレーム数。速さ×これ＝射程</summary>
	int bulletLifeFrames_ = 40;
	/// <summary>
	/// 弾の大きさ（当たりの半径）。腕の先（足元から約 2.4）から撃っても、背の低い敵（walker は 1.8）に届く大きさにする
	/// </summary>
	float bulletScale_ = 0.7f;
	/// <summary>弾を腕の先（ブラスターの砲身の先）から出すか。false なら下の muzzleOffset で体の中心から</summary>
	bool useArmMuzzle_ = true;
	/// <summary>砲身のボーン（根元）から先端までの長さ（モデルの単位。モデルの大きさが掛かる）</summary>
	float muzzleTipForward_ = 0.19f;
	/// <summary>弾が出る位置（腕の先が取れないとき）。体の中心から横へどれだけ離すか</summary>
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

	// --- ダメージ ---
	/// <summary>体力の最大。コンボイの謎のように一撃でやられるようにするなら 1</summary>
	int maxHp_ = 3;
	int hp_ = 3;
	/// <summary>やられた直後に無敵になるフレーム数。このあいだ点滅する</summary>
	int damageInvincibleFrames_ = 90;
	int damageInvincibleTimer_ = 0;
	/// <summary>弾かれて操作できないフレーム数</summary>
	int knockbackFrames_ = 15;
	int knockbackTimer_ = 0;
	/// <summary>弾かれる速さ（横・上）</summary>
	float knockbackSpeedX_ = 0.15f;
	float knockbackSpeedY_ = 0.2f;
	bool isDefeated_ = false;

	// --- 突進で弾き返される ---
	/// <summary>弾き返されて操作できないフレーム数</summary>
	int rushBounceFrames_ = 12;
	/// <summary>弾き返される速さ（横・上）</summary>
	float rushBounceSpeedX_ = 0.25f;
	float rushBounceSpeedY_ = 0.2f;
	/// <summary>弾き返されたあと、相手に触れていてもダメージを受けないフレーム数（点滅はしない）</summary>
	int rushBounceGraceFrames_ = 20;
	int bounceGraceTimer_ = 0;

	Mode mode_ = kHumanoid;
};
