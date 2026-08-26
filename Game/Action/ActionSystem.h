#pragma once
#include "ActionTable.h"
#include "Game/Battle/BulletSpawner.h"
#include "Game/Battle/HitInfo.h"
#include "Game/Character/InputCommand.h"
#include "Math/MyMath.h"
#include <string>
#include <vector>

/// <summary>
/// ボーンのワールド行列を引く窓口。
/// </summary>
/// <remarks>
/// `ITargetProvider` や `IBulletSpawner` と同じ考え方です。アクション層が
/// Model や描画を知らないまま「そのボーンが今どこにあるか」だけを受け取れるようにします。
///
/// 実装は Character です。検証テストでは、決め打ちの行列を返す偽物を差せば足ります。
/// </remarks>
class IJointMatrixProvider {
public:
	virtual ~IJointMatrixProvider() = default;

	/// <summary>ボーンのワールド行列を引きます。持っていなければ false。</summary>
	virtual bool TryGetJointWorldMatrix(const std::string& name, MyMath::Matrix4x4& out) const = 0;
};

/// <summary>
/// 技の発生・持続・硬直・弾数・キャンセルを司る層。
/// </summary>
/// <remarks>
/// Locomotion（移動層）と並行して走る2軸目です。「移動しながら射撃」は
/// 2つの層が同時に動いているだけで、組み合わせを状態として持ちません。
///
/// 硬直中の移動禁止は FilterCommand で入力を伏せる形で表現します。
/// Locomotion 側に「今は技中か」を教える必要が無いので、あちらは何も変わりません。
///
/// Locomotion と同様、このクラスは描画に一切依存しません。
/// フレームデータの検証をゲームを起動せずに回せる状態を保ってください。
/// </remarks>
class ActionSystem {
public:
	/// <summary>技の進行段階</summary>
	enum class Phase {
		None,     ///< 技を出していない
		/// <summary>
		/// 突進中。相手に届くまで伸びるので、長さは距離によって変わります。
		/// </summary>
		/// <remarks>
		/// この段階のあいだ actionFrame_ は進みません。発生・キャンセル受付・派生受付は
		/// すべて「斬りかかりが始まってから」で数えます。そうしないと遠距離から
		/// 出した格闘だけ受付が閉じた状態で始まってしまいます。
		/// </remarks>
		Advance,
		Startup,  ///< 発生中。まだ弾は出ていない
		Active,   ///< 持続中。この最初のフレームで発射する
		Recovery, ///< 硬直中
	};

	/// <summary>
	/// 技の発動に必要な、この機体まわりの情報。
	/// </summary>
	/// <remarks>
	/// ActionSystem が Character を直接参照しないで済むように、必要なものだけ渡します。
	/// </remarks>
	struct Context {
		/// <summary>機体の足元座標</summary>
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		/// <summary>機体の向き（ラジアン）</summary>
		float facingYaw = 0.0f;

		/// <summary>
		/// 銃口ボーンの姿勢を引く窓口。
		/// </summary>
		/// <remarks>
		/// 引けた場合、BulletSpec::muzzleOffset を**そのボーンの空間**で解釈します。
		/// 腕のモーションや上半身の追従がそのまま発射位置に乗るので、銃の先から弾が出ます。
		/// 引けなければ、機体ローカルのオフセットを機体の向きで回す方式に落ちます。
		///
		/// **技ごとに別のボーンを指せるように、行列ではなく窓口を渡しています。**
		/// 手に持った銃と頭部バルカンでは出どころが違うためです。
		/// 実装するのは Character（描画側）で、アクション層はボーンの存在も
		/// モデルの構造も知りません。
		/// </remarks>
		const IJointMatrixProvider* joints = nullptr;

		/// <summary>
		/// 上半身が実際に向いている方向（ワールドの単位ベクトル）。
		/// </summary>
		/// <remarks>
		/// `BulletSpec::aimAlongUpperBody` の技だけが使います。
		/// **背骨の限界で頭打ちになった後の値**なので、真横より後ろの相手には向きません。
		///
		/// ボーンの姿勢ではなく狙いの角度から作ってください。ボーンから取ると
		/// 「アニメーションを挙動の根拠にしない」という約束が崩れ、
		/// モーションを差し替えた瞬間に弾の飛ぶ向きが変わります。
		/// </remarks>
		MyMath::Vector3 upperBodyForward = { 0.0f, 0.0f, 1.0f };

		/// <summary>弾の発射先。nullptr なら撃てません</summary>
		IBulletSpawner* bullets = nullptr;

		/// <summary>誘導先。nullptr なら直進します</summary>
		const ITargetProvider* target = nullptr;

		/// <summary>誘導させてよい距離内か（赤ロック）。false なら誘導を切ります</summary>
		bool isRedLock = false;

		/// <summary>技を出せない状態か（着地硬直・オーバーヒート・被弾・撃破）</summary>
		bool isActionLocked = false;

		/// <summary>撃った本人。自分の弾に当たらないようにするために弾へ渡します</summary>
		const IHittable* owner = nullptr;

		/// <summary>
		/// 格闘の判定対象。nullptr なら格闘は誰にも当たりません。
		/// </summary>
		/// <remarks>
		/// 弾と違って近接判定は撃った側が自分で解決するので、対象の一覧がここに要ります。
		/// 撃破済みや無敵の相手は IsHittable が false を返すので、外しておく必要はありません。
		/// </remarks>
		const std::vector<IHittable*>* hittables = nullptr;
	};

	void Initialize(const ActionTable* table);

	/// <summary>
	/// 1フレーム分の技の処理を行います。Locomotion より先に呼んでください。
	/// </summary>
	void Update(const InputCommand& command, const Context& context);

	/// <summary>
	/// Locomotion に渡す入力を作ります。硬直中は移動入力を伏せます。
	/// </summary>
	InputCommand FilterCommand(const InputCommand& command) const;

	/// <summary>
	/// このフレームに Locomotion へ渡す移動速度を取り出します。
	/// </summary>
	/// <remarks>
	/// 格闘の突進です。false のフレームは何もせず、Locomotion の通常の移動に任せてください。
	/// Update を呼んだ直後の値なので、毎フレーム引き直す必要があります。
	/// </remarks>
	/// <returns>突進中なら true。out に1フレーム分の移動量が入ります</returns>
	bool GetAdvanceVelocity(MyMath::Vector3& out) const;

	/// <summary>
	/// 今持っているべき武器のサブメッシュ名。技中でない、または指定が無ければ空。
	/// </summary>
	const std::string& GetCurrentWeapon() const;

	/// <summary>実行中の技。技中でなければ nullptr</summary>
	const ActionData* GetCurrentAction() const;

	Phase GetPhase() const { return phase_; }
	bool IsBusy() const { return phase_ != Phase::None; }

	/// <summary>技開始からの通算フレーム。入力を受けたフレームが1です。</summary>
	int GetActionFrame() const { return actionFrame_; }

	/// <summary>近接判定が当たった回数。検証とデバッグ表示用</summary>
	int GetMeleeHitCount() const { return meleeHitCount_; }

	/// <summary>指定の入力に対応する技の残弾。持っていない技は0を返します。</summary>
	int GetAmmo(ActionInput input) const;

	/// <summary>指定の入力に対応する技の最大弾数。持っていない技は0を返します。</summary>
	int GetAmmoMax(ActionInput input) const;

	/// <summary>
	/// 指定の入力に対応する技のアイコン。持っていない技と、指定の無い技は空を返します。
	/// </summary>
	/// <remarks>
	/// **HUDが武装欄の絵を引くための口です。** 絵は機体ごとに違うので、
	/// コードに機体名で分岐を書かずに済むよう、技表から取れるようにしてあります。
	/// </remarks>
	const std::string& GetIcon(ActionInput input) const;

	/// <summary>
	/// 次の1発が戻るまでの進捗（0〜1）。
	/// </summary>
	/// <remarks>
	/// HUDの「リロード中」表示のための取り出し口です。満タン・弾数無限・
	/// 持っていない技は0を返します。
	///
	/// マガジン式は撃ち切るまで回復が始まらないので、残弾があるあいだは0のままです。
	/// 表示側は「0のまま動かない＝まだ回復が始まっていない」として扱えます。
	/// </remarks>
	float GetReloadRate(ActionInput input) const;

	/// <summary>ImGuiに技の進行と残弾を出します。</summary>
	void DrawImGui();

private:
	/// <summary>入力に対応する技を出せるか調べ、出せたら true。</summary>
	bool TryStartAction(const InputCommand& command);

	/// <summary>技を1つ試します。</summary>
	bool TryStartOne(ActionInput input, bool triggered);

	/// <summary>
	/// 技を差し替えます。呼んだフレームがその技の1フレーム目になります。
	/// </summary>
	void StartAction(int index);

	/// <summary>ステップ・BDへのキャンセルが成立していれば技を終わらせ、true を返します。</summary>
	bool TryCancel(const InputCommand& command);

	/// <summary>別の技へのキャンセルが成立していれば差し替えて true を返します。</summary>
	bool TryCancelIntoAction(const InputCommand& command);

	/// <summary>格闘ボタンの先行入力を覚えます。</summary>
	void BufferDerive(const InputCommand& command);

	/// <summary>派生の受付が開いていれば次の段へ差し替えて true を返します。</summary>
	bool TryDerive();

	/// <summary>弾を発射します。</summary>
	void FireBullet(const Context& context);

	/// <summary>近接判定を1フレーム分解決します。1段につき1回しか当たりません。</summary>
	void ResolveMeleeHit(const Context& context);

	/// <summary>この技がこのフレームに要求する突進速度を求めます。</summary>
	void UpdateAdvance(const Context& context);

	/// <summary>弾数の自然回復を進めます。</summary>
	void UpdateReload();

	/// <summary>弾を1発消費します。撃てないなら false。ammoMax が0以下の技は無限。</summary>
	bool ConsumeAmmo(int index);

	/// <summary>その入力のボタンがこのフレームに押されたか。</summary>
	static bool IsTriggered(ActionInput input, const InputCommand& command);

	/// <summary>その入力のボタンを押し続けているか。押しっぱなし撃ちの判定に使います。</summary>
	static bool IsHeld(ActionInput input, const InputCommand& command);

	/// <summary>
	/// このフレームの持続の上限。押しっぱなし撃ちの技だけ、押下によって伸び縮みします。
	/// </summary>
	static int ActiveLimit(const ActionData& action, const InputCommand& command);

	void ChangePhase(Phase next);

	static const char* GetPhaseName(Phase phase);

	const ActionTable* table_ = nullptr;

	Phase phase_ = Phase::None;
	/// <summary>現在の段階に入ってからの経過フレーム</summary>
	int phaseFrame_ = 0;
	/// <summary>斬りかかりが始まってからの通算フレーム。キャンセル・派生の受付に使う</summary>
	int actionFrame_ = 0;
	/// <summary>実行中の技の添字。-1 なら技中でない</summary>
	int currentIndex_ = -1;

	/// <summary>連射の残り発数。1発目は発生フレームで撃つので、そこで burstCount-1 が入る</summary>
	int burstRemaining_ = 0;
	/// <summary>次の1発までの残りフレーム</summary>
	int burstTimer_ = 0;

	/// <summary>
	/// 撃っている途中で弾倉が空になったか（`ammoPerBullet` の技だけ）。
	/// </summary>
	/// <remarks>
	/// 押し続けていても持続を打ち切って硬直へ移らせるための旗です。
	/// 残弾そのものを見ないのは、**リロードで1発戻った瞬間に射撃が再開する**のを
	/// 避けるためです（マシンガンが息継ぎしながら無限に撃ち続けて見えます）。
	/// </remarks>
	bool isAmmoEmpty_ = false;

	/// <summary>
	/// 次に撃つのが左右どちらの砲門か（`mirrorMuzzle` の技だけ）。
	/// </summary>
	/// <remarks>
	/// 技をまたいで持ち越しません（`StartAction` で戻します）。
	/// 撃つたびに反転するので、押しっぱなしのあいだ左右が交互に出ます。
	/// </remarks>
	bool muzzleFlipped_ = false;

	/// <summary>技ごとの残弾。table_ の添字と対応</summary>
	std::vector<int> ammo_;
	/// <summary>技ごとのリロード経過フレーム</summary>
	std::vector<int> reloadTimers_;

	/// <summary>
	/// 派生の先行入力。受付が開く前に押した格闘ボタンをここに溜めます。
	/// </summary>
	/// <remarks>
	/// 受付フレームちょうどに押すことを要求すると、連撃が目押しゲームになります。
	/// 受付を過ぎたら捨てるので、次の技へ持ち越すことはありません。
	/// </remarks>
	bool pendingDerive_ = false;

	/// <summary>今の段が既に当たったか。1段で何度も当たらないようにするため</summary>
	bool hasHitThisAction_ = false;

	/// <summary>
	/// 突進が相手に届いたか（stopDistance まで詰めたか）。
	/// </summary>
	/// <remarks>
	/// UpdateAdvance が毎フレーム立て直します。これが立った次のフレームに
	/// 斬りかかりへ移ります。判定に使う距離の計算を1箇所に集めるための持ち回りです。
	/// </remarks>
	bool advanceReached_ = false;

	/// <summary>
	/// 突進で追える相手がいるか（ロックがあり、maxRange の内側にいるか）。
	/// </summary>
	/// <remarks>
	/// 追える相手がいないときに突進を伸ばすと、当たらないと分かっている方向へ
	/// 1秒以上飛び続けることになるので、その場合は伸ばさずに振ります。
	/// StartAction では true から始めます。UpdateAdvance が最初の評価を返すまで
	/// false のままだと、相手がいても1フレーム目に打ち切られてしまうためです。
	/// </remarks>
	bool advanceHasTarget_ = true;

	/// <summary>このフレームに突進しているか</summary>
	bool hasAdvance_ = false;
	/// <summary>突進の1フレーム分の移動量</summary>
	MyMath::Vector3 advanceVelocity_ = { 0.0f, 0.0f, 0.0f };

	/// <summary>近接判定が当たった通算回数</summary>
	int meleeHitCount_ = 0;
};
