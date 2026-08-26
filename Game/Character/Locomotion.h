#pragma once
#include "Game/Battle/HitInfo.h"
#include "InputCommand.h"
#include "Math/MyMath.h"

/// <summary>
/// 機体の移動とブーストゲージを司るクラス。
/// </summary>
/// <remarks>
/// EXVS系の移動挙動（ブースト上昇・ブーストダッシュ・ステップ・オーバーヒート）を
/// すべてここに集約します。攻撃アクション側はこのクラスの状態を「問い合わせる」だけにし、
/// 座標を直接書き換えないでください。
///
/// 時間はすべて 60fps 基準の「1フレームあたり」で扱います（秒で持たない）。
/// 技の発生・硬直フレームと単位を揃えるためで、これを崩すと調整が破綻します。
/// </remarks>
class Locomotion {
public:
	/// <summary>移動状態</summary>
	enum class State {
		Ground,    ///< 接地（歩行・走行）
		Rise,      ///< ブースト上昇
		BoostDash, ///< ブーストダッシュ（BD）
		Step,      ///< ステップ
		Fall,      ///< 自由落下（ブースト非使用）
		Landing,   ///< 着地硬直
		Overheat,  ///< オーバーヒート落下（行動不能）
		Stagger,   ///< よろけ（被弾。短い硬直だけで転ばない）
		Down,      ///< ダウン（吹き飛ばされて転がる。着地しても寝たまま）
		StandUp,   ///< 起き上がり（無敵はここを抜けたときに張る）
		Defeated,  ///< 撃破。倒れたまま動かない
	};

	/// <summary>
	/// 挙動の調整値。ImGuiから実行中に弄って手触りを詰めるための塊です。
	/// </summary>
	struct Parameters {
		// --- ブーストゲージ ---
		float boostMax = 100.0f;            ///< ゲージ最大値
		/// <summary>
		/// 地上に降りてからブーストの回復が始まるまでの待ちフレーム。
		/// </summary>
		/// <remarks>
		/// ステップが終わった直後に全快すると、ステップ→BD が消費なしで繋がってしまいます。
		/// ここに待ちを入れることで、ステップ後すぐのBDはちゃんとゲージを食います。
		/// 着地硬直（Landing）から戻る経路は硬直明けに全快済みなので、この待ちの影響を受けません。
		/// </remarks>
		int groundRecoveryDelay = 20;
		float riseCost = 0.55f;             ///< 上昇1フレームあたりの消費
		float boostDashInitialCost = 12.0f; ///< BD初動の消費（1回分）
		float boostDashCost = 0.42f;        ///< BD継続1フレームあたりの消費
		float stepCost = 14.0f;             ///< ステップ1回の消費
		/// <summary>
		/// ステップを伸ばしている1フレームあたりの消費。
		/// </summary>
		/// <remarks>
		/// 最短の stepFrames を過ぎてから、ボタンを押している間だけ減ります。
		/// 尽きたらそこで伸ばすのをやめ、ステップを終えた時点でオーバーヒートします。
		/// BDの継続（boostDashCost）より高くしておかないと、伸ばしステップのほうが
		/// 安くて速い移動手段になってしまいます。
		/// </remarks>
		float stepExtendCost = 1.00f;
		/// <summary>
		/// 技に浮かされている1フレームあたりの消費（格闘中の滞空）。
		/// </summary>
		/// <remarks>
		/// 外部から速度を指示されて空中に留まっているあいだ減ります。地上では取りません。
		/// 尽きたらオーバーヒートし、技も畳まれて落ちます。
		/// このクラスは指示の出どころ（格闘）を知らないので、
		/// 「浮かされているなら食う」という形にしています。
		/// </remarks>
		float actionHoverCost = 0.10f;

		// --- 速度（1フレームあたりの移動量）---
		float walkSpeed = 0.30f;      ///< 地上移動
		float riseSpeed = 0.32f;      ///< 上昇
		float riseMoveSpeed = 0.22f;  ///< 上昇中の水平移動
		float boostDashSpeed = 0.72f; ///< BD
		float stepSpeed = 0.95f;      ///< ステップ

		// --- 落下 ---
		float gravity = 0.020f;      ///< 重力加速度
		float maxFallSpeed = 0.75f;  ///< 落下速度の上限

		// --- 硬直 ---
		int stepFrames = 13;             ///< ステップの最短持続フレーム（ボタンを離したときの長さ）
		/// <summary>
		/// ステップボタンを押し続けたときに伸びる上限フレーム。
		/// </summary>
		/// <remarks>
		/// 離した時点で終わるので、実際の長さは stepFrames 〜 ここの間で変わります。
		/// 伸ばしているあいだは stepExtendCost を毎フレーム消費します。
		/// stepFrames より小さい値を入れても、最低 stepFrames は出ます。
		/// </remarks>
		int stepMaxFrames = 24;
		/// <summary>ブースト満タンで着地したときの硬直</summary>
		int landingFrames = 6;
		/// <summary>
		/// ブーストが空に近い状態で着地したときの硬直。
		/// </summary>
		/// <remarks>
		/// landingFrames との間を残量で線形に補間します。無駄にブーストを吐くと
		/// 着地が重くなる、という圧を作るための値です。
		/// オーバーヒート落下からの着地だけは別枠で overheatLandingFrames を使います。
		/// </remarks>
		int landingFramesLow = 16;
		int overheatLandingFrames = 30;  ///< オーバーヒート着地の硬直

		/// <summary>
		/// BD中に「ジャンプも方向入力も無い」状態が続いてから落下に移るまでの猶予フレーム。
		/// </summary>
		/// <remarks>
		/// 方向入力を入れているあいだはBDが続くので、この猶予が効くのは
		/// 完全に入力を切った後だけです。慣性ジャンプの「離す→押し直す」を
		/// 受け付けるための時間でもあります。0にすると入力を切った瞬間に落ちます。
		/// </remarks>
		int boostDashReleaseGraceFrames = 10;

		// --- 被弾 ---
		/// <summary>よろけの硬直フレーム</summary>
		int staggerFrames = 24;
		/// <summary>よろけたときに押し戻される速度</summary>
		float staggerKnockback = 0.18f;
		/// <summary>ダウン時に吹き飛ばされる水平速度</summary>
		float downKnockback = 0.45f;
		/// <summary>ダウン時に浮き上がる初速</summary>
		float downLaunchSpeed = 0.30f;
		/// <summary>ダウンして着地してから起き上がりに移るまでのフレーム</summary>
		int downLyingFrames = 40;
		/// <summary>起き上がりモーションのフレーム</summary>
		int standUpFrames = 20;

		// --- その他 ---
		float groundY = 0.0f;        ///< 地面の高さ
		float groundFriction = 0.35f;///< 地上での目標速度への追従率（1で慣性なし）
		float airFriction = 0.03f;   ///< 空中での目標速度への追従率（小さいほど慣性が残る）
		float turnRate = 0.50f;      ///< 進行方向へ向き直る速さ（0〜1）。BDの180度反転もこれで回る

		/// <summary>BD中に進行方向を入力方向へ寄せる率（0で完全固定、大きいほどよく曲がる）</summary>
		float boostDashTurnRate = 0.03f;
		/// <summary>
		/// この速度以上で移動していたら、進行方向を向きます。
		/// </summary>
		/// <remarks>
		/// 地上・上昇・落下で共通です。これを下回っているあいだは**向きを変えません**。
		/// 止まっても勝手にロック対象へ向き直らないので、振り向いた向きがそのまま残ります。
		/// 入力ではなく速度で見ているので、慣性ジャンプのように入力を切って飛んでいる間も
		/// 勢いの向きを向き続けます。
		///
		/// 移動入力の前後左右はロック対象基準のままなので、操作感は変わりません。
		/// 変わるのは見た目の向きだけです。
		/// </remarks>
		float movementFacingSpeed = 0.10f;
		/// <summary>慣性ジャンプの上昇中の水平速度の減衰率（小さいほど勢いが残る）</summary>
		float inertiaRiseFriction = 0.010f;

		/// <summary>
		/// 慣性ジャンプから落下に移った後の水平速度の減衰率。
		/// </summary>
		/// <remarks>
		/// 通常の airFriction より小さくしておかないと、ジャンプを離した瞬間に失速して
		/// 「慣性で飛んでいる」感じが出ません。慣性ジャンプの飛距離はここで決まります。
		/// </remarks>
		float inertiaFallFriction = 0.008f;
	};

	void Initialize(const MyMath::Vector3& position);

	/// <summary>
	/// 1フレーム分の移動処理を行います。
	/// </summary>
	/// <param name="command">抽象化済みの入力</param>
	void Update(const InputCommand& command);

	// --- 状態の取得 ---
	const MyMath::Vector3& GetPosition() const { return position_; }
	const MyMath::Vector3& GetVelocity() const { return velocity_; }

	/// <summary>ステップ・BDで固定した進行方向（正規化済み）。</summary>
	/// <remarks>
	/// ステップ中は機体がこの向きへ向き直るので、モーションの方向分け（前後左右）は
	/// 「踏み出す前の facingYaw」とこの向きの差で判定してください。
	/// 踏み出した後の向きで測ると、向き直りが進んだぶんだけ分類がぶれます。
	/// </remarks>
	const MyMath::Vector3& GetLockedDirection() const { return lockedDirection_; }
	float GetFacingYaw() const { return facingYaw_; }
	State GetState() const { return state_; }
	int GetStateFrame() const { return stateFrame_; }
	float GetBoostGauge() const { return boostGauge_; }
	float GetBoostRate() const { return boostGauge_ / parameters_.boostMax; }
	bool IsGrounded() const { return state_ == State::Ground || state_ == State::Landing; }
	bool IsOverheat() const { return state_ == State::Overheat; }

	/// <summary>
	/// 今このフレーム、自分を狙っている弾の誘導を切っているか。
	/// </summary>
	/// <remarks>
	/// **ステップしているあいだずっと切ります。** 踏み出した瞬間だけではありません。
	/// ステップはボタンを押していると `stepMaxFrames` まで伸びるので、
	/// 伸ばしたぶんも自動でついてきます。
	///
	/// **BDは含みません。** ステップだけが誘導を切る、というのが間合いの根拠です。
	/// ここにBDを足すと、飛び回っているだけで弾が当たらなくなります。
	///
	/// 無敵ではありません。**誘導が切れて直進になるだけ**なので、
	/// 進路上に居続ければ普通に当たります。
	/// </remarks>
	bool IsBreakingHoming() const { return state_ == State::Step; }

	/// <summary>被弾でのけぞっている最中か（よろけ・ダウン・起き上がり）</summary>
	bool IsHitReacting() const {
		return state_ == State::Stagger || state_ == State::Down || state_ == State::StandUp;
	}

	/// <summary>
	/// ダウンして地面に着いてから起き上がるまでの、攻撃が通らない状態か。
	/// </summary>
	/// <remarks>
	/// **落ちているあいだは含みません。** そこはダウン追撃を通す窓です
	/// （追撃してもダウンはやり直されないので、起き上がりが遅れることはありません）。
	///
	/// 起き上がった後の無敵は `Status` が別に持ちます（`invincibleFramesAfterDown`）。
	/// ここは「寝ているあいだ」だけを見ます。
	/// </remarks>
	bool IsDownInvincible() const {
		return (state_ == State::Down && hasLandedWhileDown_) || state_ == State::StandUp;
	}

	bool IsDefeated() const { return state_ == State::Defeated; }

	/// <summary>
	/// 行動を受け付けない状態か（着地硬直・オーバーヒート・被弾・撃破）。
	/// </summary>
	/// <remarks>
	/// ActionSystem はこれを見て技を中断します。被弾状態をここに含めているので、
	/// 「撃たれたら技が止まる」の配線を別途書く必要がありません。
	/// </remarks>
	bool IsActionLocked() const {
		return state_ == State::Landing || state_ == State::Overheat
			|| IsHitReacting() || IsDefeated();
	}

	/// <summary>
	/// 被弾の反応を強制します。Status の判定結果を受けて Character が呼びます。
	/// </summary>
	/// <param name="reaction">よろけかダウンか</param>
	/// <param name="direction">被弾方向（弾の進行方向）。この向きへ押し出されます</param>
	/// <param name="isDefeated">撃破されたか。true なら起き上がらずに倒れたまま残ります</param>
	void ApplyHitReaction(HitReaction reaction, const MyMath::Vector3& direction, bool isDefeated);

	/// <summary>
	/// 起き上がりが完了したフレームか。true のフレームに無敵を張ってください。
	/// </summary>
	bool HasJustStoodUp() const { return hasJustStoodUp_; }

	/// <summary>
	/// 撃破状態を解除して、その場の地上から動ける状態に戻します。
	/// </summary>
	/// <remarks>
	/// Defeated には自力で抜ける経路がありません。HPだけ戻しても
	/// 行動不能のままなので、復帰させるときは必ずこちらも呼んでください。
	/// </remarks>
	void Revive();

	/// <summary>
	/// 撃破状態を解除して、指定した位置の地上から動ける状態に戻します（再出撃）。
	/// </summary>
	/// <remarks>
	/// **高さは無視して `groundY` に着けます。** 浮遊機体はその浮遊高度に、
	/// 地上機は地面に立ちます。空中の座標を渡しても浮いたままにはなりません。
	///
	/// 撃破されていない機体に呼んでも動きます（瞬間移動になります）。
	///
	/// **向きも戻します。** 既定は正面（+Z）です。位置だけ戻して向きを残すと、
	/// やり直した直後に前回の最後の向きで立っている機体ができます。
	/// </remarks>
	/// <param name="facingYaw">復帰時の向き（ラジアン）。省略すると正面</param>
	void Revive(const MyMath::Vector3& position, float facingYaw = 0.0f);

	/// <summary>
	/// 移動入力の基準となる向き（ラジアン）を設定します。
	/// </summary>
	/// <remarks>
	/// M0ではカメラのyawを渡します。M1でロックオンを入れたら、
	/// 「自機→ロック対象」の向きに差し替えるだけで EXVS の相対移動になります。
	/// </remarks>
	void SetMoveBasisYaw(float yaw) { moveBasisYaw_ = yaw; }

	/// <summary>
	/// ロック対象がどちらにいるかを教えます。
	/// </summary>
	/// <remarks>
	/// 使うのは**ステップのときだけ**です。ステップは相手のほうへ向き直るので、
	/// そこだけ対象の方向が必要になります。それ以外の状態の向きは進行方向だけで決まるので、
	/// ここで渡した値は影響しません。
	///
	/// 毎フレーム呼んでください。ロックが外れたら hasLock を false にすると、
	/// ステップも踏み出した方向を向くようになります。
	/// </remarks>
	void SetLockYaw(bool hasLock, float yaw = 0.0f);

	/// <summary>ロック方向を渡されているか。</summary>
	bool HasLockYaw() const { return hasLockYaw_; }

	/// <summary>
	/// ロック対象の方向（ラジアン）。
	/// </summary>
	/// <remarks>
	/// **ステップ中に機体が向く先**でもあります。ステップのモーションを前後左右へ
	/// 振り分けるときは、踏み出す前の向きではなくこちらを基準にしてください。
	/// </remarks>
	float GetLockYaw() const { return lockYaw_; }

	/// <summary>
	/// この1フレーム、ロック対象を向いて水平の勢いを殺します（振り向き撃ち）。
	/// </summary>
	/// <remarks>
	/// 効くのは次の Update 1回だけです。続けたいなら毎フレーム呼び直してください。
	/// SetLockYaw でロック方向を渡していない場合は何も起きません。
	///
	/// このクラスは「なぜ向かされたのか」を知りません。射撃の都合は呼ぶ側
	/// （Character）に持たせてください。SetExternalVelocity と同じ約束です。
	/// </remarks>
	void RequestTurnToLock();

	/// <summary>
	/// この1フレーム、ロック対象を向きます。**勢いは殺しません。**
	/// </summary>
	/// <remarks>
	/// `RequestTurnToLock` との違いは水平の速度を触らないことだけです。
	/// 「撃ちながら横へ流れる」機体はこちらを使ってください。
	/// 向き直りは `turnRate` ぶんずつなので、こちらも滑らかに回ります。
	///
	/// 効くのは次の Update 1回だけです。続けたいなら毎フレーム呼び直してください。
	/// SetLockYaw でロック方向を渡していない場合は何も起きません。
	///
	/// 同じフレームに `RequestTurnToLock` も要求されていたら、そちらが優先されます
	/// （勢いを殺す側のほうが強い指示なので）。
	/// </remarks>
	void RequestFaceLock();

	/// <summary>
	/// 次の1フレームの速度を外部から上書きします（格闘の突進に使います）。
	/// </summary>
	/// <remarks>
	/// 効くのは次の Update 1回だけです。続けたいなら毎フレーム呼び直してください。
	/// 上書きされたフレームは重力も摩擦も効かないので、渡した値がそのまま移動量になります。
	///
	/// このクラスは「誰が何のために指示したのか」を知りません。技の存在を移動層に
	/// 持ち込まないための約束なので、ここに「格闘中か」のような状態を足さないでください。
	/// 足したくなったら、それは呼ぶ側（ActionSystem）に持たせる合図です。
	/// </remarks>
	void SetExternalVelocity(const MyMath::Vector3& velocity);

	/// <summary>
	/// 座標を直接ずらします（機体同士の押し合いに使います）。
	/// </summary>
	/// <remarks>
	/// 速度ではなく座標を動かすので、慣性も状態も変わりません。押された勢いが
	/// 残ってほしくない（押し返されて滑り続けない）ためです。
	///
	/// **Update の後に呼んでください。** 先に呼ぶと、そのフレームの移動計算に
	/// 巻き込まれて押し出しが打ち消されます。
	///
	/// このクラスは「誰に押されたのか」を知りません。SetExternalVelocity と同じ約束です。
	/// </remarks>
	void Push(const MyMath::Vector3& displacement) { position_ += displacement; }

	/// <summary>
	/// この面にめり込む向きの速度成分だけを消します（＝面に沿って滑る）。
	/// </summary>
	/// <param name="normal">面の内向き単位ベクトル。ゼロベクトルなら何もしません</param>
	/// <remarks>
	/// `Push` は座標しか動かさないので、押し戻しても**速度は面の外を向いたまま残ります**。
	/// 機体の向きは速度から決めているため（`FacingMode::Movement`）、
	/// それだけだと**外を向いたまま横滑りします**。
	///
	/// 押し合いは一瞬なので `Push` だけで足りていますが、フィールド制限のように
	/// 数秒押し付け続けられる拘束ではこれが目に見えます。
	///
	/// このクラスは面の出どころ（フィールドなのか地形なのか）を知りません。
	/// `Push` と同じく「面と法線」だけ受け取ります。
	///
	/// **Push と同じく Update の後に呼んでください。**
	/// </remarks>
	void SlideVelocity(const MyMath::Vector3& normal);

	Parameters& GetParameters() { return parameters_; }

	/// <summary>ImGuiに調整UIとデバッグ表示を出します。</summary>
	void DrawImGui();

private:
	/// <summary>状態を切り替えます（経過フレームのリセットを込みで行う）</summary>
	void ChangeState(State next);

	/// <summary>入力を moveBasisYaw_ 基準のワールド方向ベクトルに変換します。</summary>
	MyMath::Vector3 MakeInputDirection(const InputCommand& command) const;

	/// <summary>ステップ・BD・上昇への割り込みを判定します。成立したら true。</summary>
	bool TryStartStep(const InputCommand& command, const MyMath::Vector3& inputDirection);
	bool TryStartBoostDash(const InputCommand& command, const MyMath::Vector3& inputDirection);


	/// <summary>
	/// 着地硬直の長さを、そのときのブースト残量から決めます。
	/// </summary>
	/// <remarks>
	/// 着地した瞬間に1回だけ計算して覚えます。硬直が明けた時点でゲージが全快するので、
	/// 毎フレーム計算すると残量が戻ったぶんだけ硬直が縮んでしまいます。
	/// </remarks>
	int CalculateLandingFrames() const;

	/// <summary>ブーストを消費します。0を割ったら true（オーバーヒート）を返します。</summary>
	bool ConsumeBoost(float amount);
	/// <summary>
	/// このフレームに機体の向きを変えるか。
	/// </summary>
	/// <remarks>
	/// 向きは「動いている方向」だけで決まります。止まっているあいだは今の向きを保ち、
	/// ロック対象のほうへ勝手に回ることはありません。
	/// ステップも Hold です。向きを変えてしまうと Step_L / Step_R の横向きモーションが
	/// 全部前ステップに見えてしまうためです。
	/// </remarks>
	enum class FacingMode {
		Hold,     ///< 今の向きを保つ
		Movement, ///< 進行方向へ向き直る
	};

	/// <summary>進行方向へ滑らかに機体を回します。</summary>
	void UpdateFacing(const MyMath::Vector3& direction);

	/// <summary>状態名を返します（ImGui表示用）。</summary>
	static const char* GetStateName(State state);

	Parameters parameters_;

	State state_ = State::Ground;
	int stateFrame_ = 0;

	MyMath::Vector3 position_ = { 0.0f, 0.0f, 0.0f };
	MyMath::Vector3 velocity_ = { 0.0f, 0.0f, 0.0f };

	float boostGauge_ = 100.0f;
	float facingYaw_ = 0.0f;
	float moveBasisYaw_ = 0.0f;

	/// <summary>ロック対象の方向。ステップの向き直りにだけ使う</summary>
	bool hasLockYaw_ = false;
	float lockYaw_ = 0.0f;

	/// <summary>このフレームに振り向き撃ちの要求が来ているか</summary>
	bool turnToLockRequested_ = false;
	/// <summary>向きだけロック方向へ（勢いは殺さない）。RequestFaceLock で立つ</summary>
	bool faceLockRequested_ = false;


	/// <summary>この Update で速度を上書きするか。使ったら倒す（1フレーム限りの契約）</summary>
	bool hasExternalVelocity_ = false;
	MyMath::Vector3 externalVelocity_ = { 0.0f, 0.0f, 0.0f };

	/// <summary>BD・ステップの進行方向（ステップは固定、BDは入力で緩やかに曲がる）</summary>
	MyMath::Vector3 lockedDirection_ = { 0.0f, 0.0f, 1.0f };

	/// <summary>
	/// 慣性ジャンプ中か。BD・落下からジャンプで上昇に移った場合に立つ。
	/// </summary>
	/// <remarks>
	/// 上昇中だけでなく、その後の落下にも効き続けます。
	/// 上昇の間だけ勢いが残っても、ジャンプを離した瞬間に通常の空気抵抗で
	/// 失速しては「慣性で飛んでいる」感じになりません。
	/// 着地とステップで落とします（どちらも勢いを意図的に殺す行動なので）。
	/// </remarks>
	bool keepInertia_ = false;

	/// <summary>着地時に長い硬直を入れるためのフラグ</summary>
	bool isOverheatLanding_ = false;

	/// <summary>今の着地硬直の長さ。着地した瞬間に残量から決めて固定する</summary>
	int landingStunFrames_ = 0;

	/// <summary>
	/// BD中にジャンプを離してからの経過フレーム。押されている間は0。
	/// </summary>
	/// <remarks>
	/// 慣性ジャンプは「離す → 押し直す」で成立しますが、離した瞬間にBDを終わらせると
	/// 押し直す前に落下へ移ってしまい、BD側の慣性ジャンプ分岐に入れません。
	/// この猶予のあいだBDを維持することで、その操作が間に合うようにしています。
	/// </remarks>
	int boostReleaseFrames_ = 0;

	/// <summary>ダウン中に一度でも接地したか（寝ている時間の計測開始の合図）</summary>
	bool hasLandedWhileDown_ = false;

	/// <summary>撃破されているか。ダウンから起き上がらせないために持つ</summary>
	bool isDefeated_ = false;

	/// <summary>起き上がりが完了したフレームだけ true</summary>
	bool hasJustStoodUp_ = false;
};
