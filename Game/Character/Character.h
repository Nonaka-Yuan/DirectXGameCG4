#pragma once
#include "EwanEngine.h"
#include "Game/Action/ActionSystem.h"
#include "Game/Effect/ExplosionEffect.h"
#include "Game/Effect/SparkEffect.h"
#include "Game/Effect/ThrusterEffect.h"
#include "Game/Battle/HitInfo.h"
#include "IController.h"
#include "Locomotion.h"
#include "MachineSpec.h"
#include "Status.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// 戦闘に参加する機体（自機・敵機の共通クラス）。
/// </summary>
/// <remarks>
/// 自機と敵機の違いは「差し込まれた IController が人間かCPUか」だけです。
/// 敵専用の移動処理を書き足したくなったら、それは AIController 側に持たせる合図です。
///
/// M2以降ここに ActionSystem（技の発生・硬直・キャンセル）と
/// Status（HP・ダウン値・覚醒ゲージ）が乗ります。
/// </remarks>
class Character : public IHittable, public IJointMatrixProvider {
public:
	/// <summary>
	/// 機体を生成します。モデルは1体につき1インスタンスを所有します。
	/// </summary>
	/// <remarks>
	/// Model はアニメーション再生時刻とスケルトンを内部に持つため、
	/// 複数体で共有すると全員が同じポーズで動いてしまいます。
	/// glTFのパース結果は Model 側でキャッシュされるので、生成コストはテクスチャと
	/// 頂点バッファの確保だけです。
	/// </remarks>
	/// <summary>
	/// 機体を組み立てます。
	/// </summary>
	/// <param name="modelName">
	/// 機体ID。モデル（`resources/&lt;機体ID&gt;/&lt;機体ID&gt;.glb`）と寸法JSONを引くキーです。
	/// 技表と噴射だけは `MachineSpec` の参照キー経由なので、別の機体のものを借りられます
	/// </param>
	/// <param name="controller">人間かCPUか。**ここだけが自機と敵機の違いです**</param>
	/// <param name="team">
	/// 陣営。誰を殴れて誰の弾が当たるかがこれで決まります。
	/// **既定値は置いていません。** 敵を追加したときに設定を忘れると、
	/// 敵同士が殴り合う・敵の弾が敵に当たる、が静かに起きるためです
	/// </param>
	void Initialize(const std::string& modelName, IController* controller, Team team,
		const MyMath::Vector3& position);

	void Update(const EwanEngine::Camera& camera);
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>ImGuiにこの機体のデバッグ情報を出します。</summary>
	void DrawImGui(const char* label);

	MyMath::Vector3 GetWorldPosition() const;

	/// <summary>ロックオンマーカーや弾の誘導が狙う、機体の中心あたりの座標。</summary>
	MyMath::Vector3 GetCenterPosition() const override;

	// --- IHittable ---
	float GetHitRadius() const override { return spec_->hitRadius; }
	bool IsHittable() const override;
	Team GetTeam() const override { return team_; }
	void ApplyHit(const HitInfo& hit) override;

	// --- IJointMatrixProvider ---

	/// <summary>
	/// ボーンのワールド行列を引きます。技ごとに違う銃口から撃つために使われます。
	/// </summary>
	/// <remarks>
	/// **前フレームのポーズです。** 技の解決は `model_->Update` より先に回るので、
	/// 1フレーム遅れます（見た目には出ません）。
	/// </remarks>
	bool TryGetJointWorldMatrix(const std::string& name, MyMath::Matrix4x4& out) const override;

	/// <summary>
	/// 今、攻撃が通らない状態か（表示用）。
	/// </summary>
	/// <remarks>
	/// 無敵は2箇所から来ます。**寝ているあいだ**（Locomotion）と、
	/// **起き上がった後のしばらく**（Status の `invincibleFramesAfterDown`）です。
	/// UIは片方だけ見ると途中で色が戻ってしまうので、必ずここを通してください。
	/// </remarks>
	bool IsInvincible() const;

	Locomotion& GetLocomotion() { return locomotion_; }
	const Locomotion& GetLocomotion() const { return locomotion_; }

	Status& GetStatus() { return status_; }
	const Status& GetStatus() const { return status_; }

	bool IsDefeated() const { return status_.IsDefeated(); }

	/// <summary>
	/// 撃破状態から復帰させます。
	/// </summary>
	/// <remarks>
	/// HPとダウン値を戻すだけでは Locomotion が Defeated のままで動けません。
	/// 復帰は必ずこちらを通してください。
	/// </remarks>
	void Revive();

	/// <summary>
	/// 指定した位置へ再出撃させます。
	/// </summary>
	/// <remarks>
	/// **機体をプールから使い回すときの入口です。** HP・ダウン値・弾数・リロード・
	/// 出しかけの技まで全部を初期状態へ戻すので、前の個体の状態は残りません。
	///
	/// 高さは無視され、機体の `floatHeight` に着けられます（`Locomotion::Revive`）。
	///
	/// **陣営とモデルは変わりません。** 別の機体として出したいなら `Initialize` からやり直しです。
	/// プールを機体IDごとに分けているのはこのためです。
	///
	/// 向きと上半身の狙いも初期化されます（`facingYaw` の既定は正面）。
	/// </remarks>
	void Revive(const MyMath::Vector3& position, float facingYaw = 0.0f);

	/// <summary>
	/// 鳴らし続けている音を止めます。
	/// </summary>
	/// <remarks>
	/// **場から退場するときに必ず呼んでください**（プールへしまう・やり直す）。
	/// 止め忘れると、いなくなった機体のバーニアが鳴り続けます。
	/// 更新が止まるだけでは止まりません（誰も止める人がいなくなるだけです）。
	/// </remarks>
	void StopSounds();

	/// <summary>
	/// この機体のモデル名。技表・AI表・噴射の設定を引くキーです。
	/// </summary>
	const std::string& GetModelName() const { return modelName_; }

	/// <summary>この機体の寸法。resources/machines/(機体名).json 由来</summary>
	const MachineSpec& GetSpec() const { return *spec_; }

	/// <summary>マテリアル設定などのためにモデルを取り出します。</summary>
	EwanEngine::Model* GetModel() { return model_.get(); }

	/// <summary>移動入力の基準となる向きを設定します（ロック時は対象への向き）。</summary>
	void SetMoveBasisYaw(float yaw) { locomotion_.SetMoveBasisYaw(yaw); }

	ActionSystem& GetActionSystem() { return action_; }
	const ActionSystem& GetActionSystem() const { return action_; }

	/// <summary>
	/// 撃った弾の行き先を設定します。設定しない機体は撃てません。
	/// </summary>
	void SetBulletManager(IBulletSpawner* bullets) { bullets_ = bullets; }

	/// <summary>
	/// バーニアの噴射エフェクトを差します。設定しない機体は噴きません。
	/// </summary>
	/// <remarks>
	/// 見た目だけのものなので、挙動は何も変わりません。1機につき1つです。
	/// </remarks>
	void SetThrusterEffect(ThrusterEffect* thruster) { thruster_ = thruster; }

	/// <summary>
	/// 被弾の火花を出す先を差します。
	/// </summary>
	/// <remarks>
	/// **弾も格闘もここに合流する**ので、攻撃の種類ごとにエフェクトを書く必要はありません。
	/// 当たった位置は `HitInfo::position` が運んできます。
	/// </remarks>
	void SetSparkEffect(SparkEffect* spark) { spark_ = spark; }

	/// <summary>
	/// 撃破の爆発を出す先を差します。差されていなければ爆発しません（見た目だけ）。
	/// </summary>
	/// <remarks>
	/// **全機で1つを共有します。** 火花と同じく、起きる場所がそのつど違うだけで持ち主はいません。
	/// </remarks>
	void SetExplosionEffect(ExplosionEffect* explosion) { explosion_ = explosion; }

	/// <summary>
	/// 描画してよいか。撃破の爆発と同時に false になります。
	/// </summary>
	/// <remarks>
	/// 当たり判定やロック候補から外すのは `IsHittable` / `IsDefeated` の担当で、
	/// これは**絵を出すかどうかだけ**です。両者を混ぜないでください。
	/// </remarks>
	bool IsVisible() const { return isVisible_; }

	/// <summary>
	/// 格闘の判定対象の一覧を設定します。設定しない機体の格闘は当たりません。
	/// </summary>
	/// <remarks>
	/// 弾と違って近接判定は撃った側が自分で解決するので、対象を知る必要があります。
	/// 参照だけを持つので、指す実体が生きているあいだ有効にしておいてください。
	/// </remarks>
	void SetMeleeTargets(const std::vector<IHittable*>* targets) { meleeTargets_ = targets; }

	/// <summary>
	/// 射撃の狙い先と、誘導してよい距離内かを設定します。
	/// </summary>
	/// <remarks>
	/// ロックオンの結果は GameScene が握っているので、毎フレームここへ流し込みます。
	/// </remarks>
	void SetAimTarget(const Character* target, bool isRedLock) {
		aimTarget_ = target;
		isRedLock_ = isRedLock;
	}

private:
	/// <summary>
	/// 技表に出てくる武器のうち、このモデルが持っているものを weaponNames_ に集めます。
	/// </summary>
	void CollectWeaponNames(const ActionTable& table);

	/// <summary>
	/// 武器のサブメッシュを出し分けます。変わったフレームだけ実際に触ります。
	/// </summary>
	void ApplyWeapon(const std::string& weapon);

	/// <summary>
	/// このモデルが持っているクリップ名を集めます（Initialize で1回だけ）。
	/// </summary>
	/// <remarks>
	/// 書き出していないクリップを PlayAnimation に渡すと、見つからない警告が
	/// 毎フレーム出力ウィンドウに積まれます。手前で弾くために覚えておきます。
	/// </remarks>
	void CollectClipNames();

	/// <summary>このモデルがそのクリップを持っているか。</summary>
	bool HasClip(const std::string& clipName) const;

	/// <summary>
	/// 上半身が実際に向いている方向（ワールドの単位ベクトル）。
	/// </summary>
	/// <remarks>
	/// **ボーンの姿勢からは作りません。** 狙いの角度（`aimYaw_` / `aimPitch_`）を、
	/// 背骨3本への配分の合計ぶんだけ機体の向きへ足して組み直します。
	///
	/// ボーンから取ると「アニメーションを挙動の根拠にしない」という約束が崩れ、
	/// モーションを差し替えた瞬間に弾の飛ぶ向きが変わります。
	/// </remarks>
	MyMath::Vector3 GetUpperBodyForward() const;

	/// <summary>
	/// 移動状態と技から再生クリップを決めて反映します。
	/// </summary>
	/// <remarks>
	/// アニメーションは「状態の結果を見せるだけ」です。
	/// 硬直やキャンセル可否の判断にクリップの再生位置を使わないでください。
	/// 逆流させるとゲームを起動せずにロジックを検証できなくなります。
	/// </remarks>
	void UpdateAnimation();

	/// <summary>
	/// 踏み出した瞬間のステップの向きを、前後左右の4クリップに振り分けます。
	/// </summary>
	void UpdateStepClip();

	/// <summary>
	/// 技を出しているあいだの機体の向きを決めます（Locomotion を回す前に呼ぶ）。
	/// </summary>
	/// <remarks>
	/// **見た目ではなく挙動です。** 向きは弾の発射方向にも格闘の判定にも効きます。
	/// 根拠が2つあり、強いほうが勝ちます。
	///
	/// 1. **振り向き撃ち**（技データの `faceTarget`）。相手に背を向けたまま出したときだけ、
	///    ロック方向へ向け直して**水平の勢いを殺します**。
	///    判定するのは「技を出した瞬間の向き」だけで、途中で測り直しません。
	/// 2. **機体ごと狙う**（`MachineSpec::faceAimWhileActing`）。上半身を捻れないリグ向けで、
	///    技のあいだロック方向を向き続けます。**勢いは殺しません。**
	/// </remarks>
	void UpdateActionFacing();

	/// <summary>
	/// 上半身だけを狙い先へ向けます（EXVS風の追従）。
	/// </summary>
	/// <remarks>
	/// 見た目だけの処理です。弾の発射方向も格闘の判定も機体の向き（facingYaw）のままなので、
	/// ここで作った角度をロジック側へ流さないでください。
	/// 背骨が waist / body / head の3本しかないので、角度は3本に配分します。
	/// 1本に全部かけると首がねじ切れて見えます。
	/// </remarks>
	void UpdateUpperBodyAim();

	/// <summary>
	/// バーニアの噴射エフェクトへ、このフレームの状態を渡します。
	/// </summary>
	/// <remarks>
	/// **モデルのポーズが決まった後に呼んでください。** 銃口と違って
	/// model_->Update の後なので、ノズルの位置は1フレーム遅れません。
	/// </remarks>
	void UpdateThruster();

	/// <summary>
	/// 移動状態が変わったフレームに音を鳴らします。
	/// </summary>
	/// <remarks>
	/// **`Locomotion` から鳴らさないための受け皿です。**
	/// あそこは描画にも音にも依存しない層なので、崩すとゲーム抜きの検証が回らなくなります。
	/// </remarks>
	void UpdateMoveSound();

	/// <summary>
	/// 技を出した瞬間と、弾が戻った瞬間に音を鳴らします。
	/// </summary>
	/// <remarks>
	/// **`ActionSystem` から鳴らさないための受け皿です**（移動の音と同じ理由）。
	/// リロードは「戻った瞬間」を外から取れないので、残弾が増えたかで見ています。
	/// </remarks>
	void UpdateActionSound();

	IController* controller_ = nullptr;
	Locomotion locomotion_;
	ActionSystem action_;
	Status status_;

	IBulletSpawner* bullets_ = nullptr;

	/// <summary>バーニアの噴射。差されていなければ噴かない（見た目だけ）</summary>
	ThrusterEffect* thruster_ = nullptr;

	/// <summary>被弾の火花。差されていなければ出ない（見た目だけ）</summary>
	SparkEffect* spark_ = nullptr;

	/// <summary>撃破の爆発。差されていなければ爆発しない（見た目だけ）</summary>
	ExplosionEffect* explosion_ = nullptr;

	/// <summary>絵を出すか。撃破の爆発と同時に false になる</summary>
	bool isVisible_ = true;
	const std::vector<IHittable*>* meleeTargets_ = nullptr;
	const Character* aimTarget_ = nullptr;
	bool isRedLock_ = false;

	/// <summary>技表が使う武器のうち、このモデルが実際に持っているサブメッシュ名</summary>
	std::vector<std::string> weaponNames_;
	/// <summary>技を出していないときに持つ武器</summary>
	std::string defaultWeapon_;

	/// <summary>弾を出すボーン名。空なら機体ローカルのオフセットで撃つ</summary>
	std::string muzzleJoint_;

#ifdef _DEBUG
	/// <summary>
	/// 銃口の位置に球を出すか。
	/// </summary>
	/// <remarks>
	/// **オフセットの値はここに持ちません。** 技表（`ActionTable`）の値を直接読みます。
	/// コピーを持つと、球だけ動いて弾は元の位置から出る食い違いが起きます。
	/// 値を動かすのは `Battle Debug → Muzzle` です。
	/// </remarks>
	bool drawMuzzle_ = false;
#endif
	/// <summary>今出している武器。同じものを毎フレーム出し直さないために覚える</summary>
	std::string currentWeapon_;

	/// <summary>
	/// この機体の寸法。MachineTable のキャッシュを指すので、寿命はアプリと同じ。
	/// </summary>
	/// <remarks>
	/// Acquire は nullptr を返さない（ファイルが無ければ既定値の実体を作る）ので、
	/// 参照する側で null チェックは要りません。
	/// </remarks>
	const MachineSpec* spec_ = nullptr;

	/// <summary>この機体のモデル名。各種テーブルを引くキーとして持っておく</summary>
	std::string modelName_;

	/// <summary>
	/// 陣営。`Initialize` で必ず受け取るので、既定値は意味を持ちません。
	/// </summary>
	/// <remarks>
	/// 撃破しても再出撃しても変わりません。プールから使い回すときも
	/// 組み立て直さないかぎり据え置きです。
	/// </remarks>
	Team team_ = Team::Enemy;

	/// <summary>アニメーションを読むファイル。PlayAnimation へ毎フレーム渡す</summary>
	std::string animationDirectory_;
	std::string animationFile_;
	/// <summary>このモデルが実際に持っているクリップ名</summary>
	std::vector<std::string> clipNames_;
	/// <summary>今流しているクリップ名。入り直しの検出に使う</summary>
	std::string currentClip_;
	/// <summary>ステップ中に流すクリップ。踏み出した瞬間に決めて、そのステップ中は変えない</summary>
	std::string stepClip_ = "Step_F";
	/// <summary>前フレームの向き。ステップの方向分けは踏み出す前の向きを基準にする</summary>
	float previousFacingYaw_ = 0.0f;

	/// <summary>前フレームの移動状態。**変わったフレームだけ音を鳴らす**ために持ちます</summary>
	Locomotion::State previousState_ = Locomotion::State::Ground;

	/// <summary>前フレームの技のフレーム数。出した瞬間を1度だけ拾うため</summary>
	int previousActionFrame_ = 0;

	/// <summary>
	/// 今鳴らし続けている音（バーニアなど）。**止めるのはこちらの責任です。**
	/// </summary>
	/// <remarks>
	/// 場から退場するとき（`StopSounds`）に必ず止めてください。
	/// 止め忘れると、いなくなった機体の音が鳴り続けます。
	/// </remarks>
	EwanEngine::Audio::VoiceHandle holdSoundVoice_ = 0;
	std::string holdSoundId_;

	/// <summary>
	/// 足音を鳴らし始める速さ（1フレームあたりの水平距離）。
	/// </summary>
	/// <remarks>
	/// 歩き速度が 0.30 なので、その半分あたり。**押し合いで少し滑っただけでは鳴りません。**
	/// </remarks>
	static constexpr float kWalkSoundSpeed = 0.12f;

	/// <summary>
	/// 前フレームの残弾（`kAllActionInputs` の並び）。**-1は「まだ見ていない」**。
	/// </summary>
	/// <remarks>増えたフレーム＝リロードが戻った瞬間、として音を鳴らします。</remarks>
	std::array<int, 4> previousAmmo_{ -1, -1, -1, -1 };

	/// <summary>上半身の追従角（機体の向きから見た相対角、ラジアン）。見た目専用</summary>
	float aimYaw_ = 0.0f;
	float aimPitch_ = 0.0f;

	/// <summary>今の技が振り向き撃ちになっているか。技を出した瞬間に決まる</summary>
	bool isTurnaroundShot_ = false;

	/// <summary>射撃腕で補う追従の重み。撃っていないときは0へ戻す</summary>
	/// <summary>腕で狙うときの角度（背骨より広い上限）</summary>
	float aimArmYaw_ = 0.0f;
	float aimArmPitch_ = 0.0f;

	float aimArmWeight_ = 0.0f;

	std::unique_ptr<EwanEngine::Model> model_;
	EwanEngine::WorldTransform worldTransform_;

	// 機体の寸法（中心の高さ・当たり半径・向きのオフセット・浮遊高度・噴射ボーン）は
	// すべて MachineSpec に移しました。機体ごとに違って当然のものだったためです。
	// resources/machines/<機体名>.json で指定します。
};
