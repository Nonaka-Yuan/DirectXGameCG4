#pragma once
#include "EwanEngine.h"
#include "Ground.h"
#include "Game/Battle/BattleHud.h"
#include "Game/Battle/BodyCollision.h"
#include "Game/Battle/BulletManager.h"
#include "Game/Battle/EnemySpawner.h"
#include "Game/Battle/WaveDirector.h"
#include "Game/Battle/FieldBounds.h"
#include "Game/Battle/FieldLimitRing.h"
#include "Game/Battle/LockOnSystem.h"
#include "Game/Camera/FollowCamera.h"
#include "Game/Effect/ThrusterEffect.h"
#include "Game/Effect/ExplosionEffect.h"
#include "Game/Effect/SparkEffect.h"
#include "Game/Effect/ThrusterTable.h"
#include "Game/AI/AIController.h"
#include "Game/AI/AIDirector.h"
#include "Game/Character/Character.h"
#include "Game/Character/PlayerController.h"
#include <memory>
#include <sstream>
#include <vector>

// 前方宣言
class SkyDome;

class BattleWorld {
public:
	BattleWorld();
	~BattleWorld();

	/// <summary>戦場の遊び方</summary>
	enum class Mode {
		/// <summary>ウェーブを進めて勝敗をつける</summary>
		Battle,
		/// <summary>
		/// 練習。技の確認だけをするモード。
		/// </summary>
		/// <remarks>
		/// **ウェーブは動きません。** 代わりに全機種を1体ずつ横一列に並べます。
		///
		/// 的は動かず（AIを止める）、**HPも減りません**（`Status::SetInvulnerable`）。
		/// 火花もよろけもダウンも今までどおり出るので、当たり方と連撃の繋がりは確かめられます。
		/// 倒れないので、並べ直しも要りません。
		///
		/// 終わりがありません。タイトルへ戻るのはシーン側の仕事です。
		/// </remarks>
		Practice,
	};

	/// <summary>戦場の決着</summary>
	enum class Result {
		/// <summary>まだついていない</summary>
		None,
		Clear,
		Failed,
	};

	/// <summary>
	/// 戦場を組み立てます。**アプリの起動時に1度だけ呼んでください。**
	/// </summary>
	/// <remarks>
	/// ここで `.glb` の読み込み・スキニングバッファ・GPUParticleのエミッター確保・
	/// HUDのテクスチャ・敵プールの確保が全部走ります。
	/// **やり直しのたびに呼ばないでください**（毎回ロード待ちが入り、GPU確保も往復します）。
	/// 遊び直すのは `Reset()` です。
	/// </remarks>
	void Initialize();

	/// <summary>
	/// 開幕の状態へ戻します（やり直し・モードの切り替え）。
	/// </summary>
	/// <remarks>
	/// 作り直しではありません。プールも読み込み済みのリソースもそのまま使い回します。
	///
	/// **種を変えると湧く位置が変わります。** 同じ種なら配置まで同じなので、
	/// 練習には向きますが繰り返すと飽きます。
	/// </remarks>
	void Reset(Mode mode, uint32_t waveSeed);

	/// <summary>
	/// 1フレーム進めます。
	/// </summary>
	/// <param name="acceptsInput">
	/// false にすると自機の入力と敵の思考が止まります。
	/// **弾も爆発もパーティクルも動き続けます** — 決着の直後に爆発を見せるための状態です
	/// </param>
	void Update(bool acceptsInput = true);

	void Draw();

	/// <summary>
	/// デバッグ表示。
	/// </summary>
	/// <remarks>
	/// **`Update` から切り出してあります。** 決着の後は戦場を止めますが、
	/// そのあいだも調整パネルは触りたいためです。
	/// `Update` より先に呼んでください（値を見てから1フレーム進める順番）。
	/// </remarks>
	void DrawImGui();

	/// <summary>決着がついたか。`Mode::Practice` では常に `None` です</summary>
	Result GetResult() const { return result_; }

	/// <summary>操作説明の絵を選ぶために、最後に触ったデバイスを外へ渡します</summary>
	InputDevice GetLastInputDevice() const { return playerController_.GetLastDevice(); }

private:
	/// <summary>
	/// ウェーブを1フレーム進め、出た指示ぶんの敵を場に出します。
	/// </summary>
	/// <remarks>
	/// **各機の Update より先に呼んでください。** 湧いた敵をそのフレームのうちに
	/// 動かさないと、1フレームだけ棒立ちの姿が出ます。
	/// 出入りがあったフレームでは `RefreshTargets` も呼び直します。
	/// </remarks>
	void UpdateWave();

	/// <summary>
	/// 勝敗を決めます（`UpdateWave` の末尾から）。
	/// </summary>
	/// <remarks>
	/// **ルールは `WaveDirector` が持っています。ここは読むだけです。**
	/// 2箇所に書くと、片方だけ直して食い違います。
	///
	/// 練習では決着をつけず、代わりに自動復帰とウェーブの巻き戻しをここでやります。
	/// </remarks>
	void UpdateResult();

	/// <summary>
	/// 練習の的を並べます（`Reset` から1度だけ）。
	/// </summary>
	/// <remarks>
	/// 全機種を1体ずつ、自機の正面に横一列。**倒れないので並べ直しは要りません。**
	/// </remarks>
	void SetUpPracticeDummies();

	/// <summary>ロック状況を自機の移動基準と向きへ反映します。</summary>
	void ApplyLockOnToPlayer();

	/// <summary>
	/// 機体同士の重なりを押し離します（全機の Update の後・カメラの前）。
	/// </summary>
	/// <remarks>
	/// カメラより前に呼ぶ必要があります。重なったままの座標でカメラを組むと、
	/// 押し離す前の暴れた向きが1フレーム画面に出ます。
	/// </remarks>
	void ResolveBodyCollisions();

	/// <summary>
	/// フィールドの外へ出た機体を押し戻します。
	/// </summary>
	/// <remarks>
	/// **必ず `ResolveBodyCollisions()` の後に呼んでください。** 逆にすると、壁際で重なった
	/// 2機を押し離す処理が最後に効いて、片方をフィールドの外へ突き飛ばします。
	///
	/// リングの濃さに使う `proximity` もここで集めます（全機のうち一番大きい値）。
	/// </remarks>
	void ApplyFieldBounds();

	/// <summary>
	/// ロック候補と弾の当たり判定対象を作り直します。
	/// </summary>
	/// <remarks>
	/// 撃破された機体を候補から外すため、倒れたタイミングで呼び直します。
	/// 生ポインタを配るので、機体を破棄する前にも必ず呼んでください。
	///
	/// **呼ぶきっかけを「どう倒したか」で判断しないでください。** 弾のヒット数で見ていたときは、
	/// 格闘で倒した相手が候補に残り続けました（格闘の判定は ActionSystem が自分で解決するので、
	/// 弾のヒット数には出てきません）。今は候補に撃破済みが混ざっていないかだけを見ています。
	/// </remarks>
	void RefreshTargets();

	// --- カメラ ---
	EwanEngine::Camera camera_;
	FollowCamera followCamera_;

	// --- デバッグカメラ ---
	bool isDebugCameraActive_ = false;
	EwanEngine::DebugCamera debugCamera_;

	// --- ライト ---
	std::unique_ptr<EwanEngine::DirectionalLight> directionalLight_;
	std::unique_ptr<EwanEngine::PointLight> pointLight_;
	std::unique_ptr<EwanEngine::SpotLight> spotLight_;

	// --- 自機 ---
	// Character は自機・敵機の共通クラス。人間が動かすかCPUが動かすかは
	// 差し込む IController だけで決まる
	std::unique_ptr<Character> player_;
	PlayerController playerController_;
	uint32_t uvCheckerHandle_ = 0;

	// --- 敵機 ---
	// Character は自機と共通。人間かCPUかは差し込む IController だけで決まる。
	//
	// 機体・AI・噴射の一組は EnemySpawner がプールとして持ちます。
	// **戦闘中に作りません**（.glb の読み込みとGPUリソースの確保が湧くたびに走るため）
	EnemySpawner enemies_;

	/// <summary>ウェーブの進行役。何をどこに出すか、勝ったか負けたかを決める</summary>
	WaveDirector waves_;

	/// <summary>ウェーブ表を渡す入れ物。毎フレーム詰め直すので使い回す</summary>
	WaveSituation waveSituation_;

	/// <summary>
	/// 攻撃権を最後に流し込んだウェーブ。**毎フレーム上書きしないための番人です。**
	/// </summary>
	/// <remarks>
	/// 毎フレーム書き戻すと、ImGui でトークン数を動かしても次のフレームで消えます。
	/// 難易度の調整はトークン数でやる以上、そこが触れないのは困ります。
	/// </remarks>
	int appliedTokenWave_ = -1;

	/// <summary>今の遊び方。`Practice` では勝敗をつけません</summary>
	Mode mode_ = Mode::Battle;

	/// <summary>決着。`Reset` で `None` に戻します</summary>
	Result result_ = Result::None;

	/// <summary>
	/// 練習で撃破されてから復帰するまでの残りフレーム。0なら復帰待ちではありません。
	/// </summary>
	/// <remarks>
	/// すぐ復帰させると爆発の途中で立ち上がります。爆発が見えるぶんだけ待ちます。
	/// </remarks>
	int practiceReviveFrames_ = 0;

	/// <summary>自機の初期位置。やり直しと練習の復帰で戻す先</summary>
	static constexpr MyMath::Vector3 kPlayerSpawn{ 0.0f, 0.0f, 0.0f };

	/// <summary>練習で撃破されてから復帰するまで（爆発が見える長さ）</summary>
	static constexpr int kPracticeReviveFrames = 90;

	/// <summary>練習で的を並べる、自機からの距離</summary>
	static constexpr float kPracticeDummyDistance = 35.0f;

	/// <summary>練習で的を並べる間隔（機体の太さ3.0の数倍。押し合いが暴れない幅）</summary>
	static constexpr float kPracticeDummySpacing = 18.0f;

	/// <summary>攻撃権の配分役。敵の強さはここのトークン数で調整する</summary>
	AIDirector aiDirector_;

	/// <summary>
	/// 自機の噴射。敵のぶんは `EnemySpawner` が機体と一組で持っています。
	/// </summary>
	/// <remarks>
	/// GPUParticle は1インスタンスにつきエミッターが1つなので、機体ごとに分ける必要があります。
	/// 調整値は `ThrusterTable` が**機体名で**持っていて、同じ機体なら全個体で共有します。
	/// </remarks>
	std::unique_ptr<ThrusterEffect> playerThruster_;

	/// <summary>
	/// 被弾の火花と銃口フラッシュ。**全機で1つ**を共有します。
	/// </summary>
	/// <remarks>
	/// 起きる場所がそのつど違うだけで持ち主はいないので、機体ごとに分ける意味がありません。
	/// </remarks>
	SparkEffect sparks_;

	/// <summary>
	/// 撃破の爆発。**全機で1つ**を共有します。
	/// </summary>
	/// <remarks>
	/// 火花と同じで、起きる場所がそのつど違うだけで持ち主はいません。
	/// 大きさだけは機体ごと（`MachineSpec::explosionScale`）です。
	/// </remarks>
	ExplosionEffect explosions_;

	// --- 爆発の見た目を詰めるための一時的な調整値 -------------------------
	// TEMP: 調整が終わったらここと BattleWorld.cpp の "Explosion Test" ブロックを消してください。
	//
	/// <summary>自機からカメラ側へどれだけ手前に出すか（＝自機の少し後ろ）</summary>
	float explosionTestBack_ = 6.0f;
	/// <summary>自機の中心からの高さのずらし</summary>
	float explosionTestHeight_ = 0.0f;
	/// <summary>発生させる大きさ。機体の explosionScale とは無関係にここで決める</summary>
	float explosionTestScale_ = 1.0f;

	/// <summary>機体同士の押し合いの調整値。`Battle Debug → Body Collision`</summary>
	BodyCollisionParameters bodyCollision_;
	/// <summary>押し合いの計算に渡す入れ物。毎フレーム詰め直すので使い回す</summary>
	std::vector<BodyCollisionEntry> bodyEntries_;
	/// <summary>bodyEntries_ と同じ並びの機体。押し出しを書き戻すのに使う</summary>
	std::vector<Character*> bodyOwners_;
	/// <summary>押し合いを止めるデバッグ用スイッチ</summary>
	bool isBodyCollisionEnabled_ = true;

	/// <summary>フィールド制限の調整値。`Battle Debug → Field Bounds`</summary>
	FieldBoundsParameters fieldBounds_;
	/// <summary>地面に敷く赤いリング。判定は持たず、下の proximity を濃さに変えるだけ</summary>
	FieldLimitRing fieldLimitRing_;
	/// <summary>全機のうち制限に一番近い値。リングの濃さの入力</summary>
	float fieldProximity_ = 0.0f;
	/// <summary>フィールド制限を止めるデバッグ用スイッチ</summary>
	bool isFieldBoundsEnabled_ = true;

	// --- 音を「変わったフレーム」で鳴らすための控え ---
	/// <summary>前フレームのロック対象。切り替わりを拾うため</summary>
	const Character* previousLockTarget_ = nullptr;
	/// <summary>前フレームの赤ロック。**入った瞬間だけ**鳴らすため</summary>
	bool wasRedLock_ = false;
	/// <summary>前フレームに制限へ近づいていたか。**越えた瞬間だけ**鳴らすため</summary>
	bool wasNearFieldLimit_ = false;

	/// <summary>この濃さを越えたら警告を鳴らす（`fieldProximity_` は0〜1）</summary>
	static constexpr float kFieldWarningProximity = 0.5f;

	// --- 戦闘システム ---
	LockOnSystem lockOn_;
	BattleHud battleHud_;

	// 弾は全機体で1つのプールを共有する。M4で敵が撃ち始めても同じものを差すだけ
	BulletManager bullets_;

	/// <summary>
	/// 当たり判定の対象。弾にも格闘にも同じものを使います。
	/// </summary>
	/// <remarks>
	/// 格闘は判定を撃った側が自分で解決するので、Character がここを参照します。
	/// 中身は毎フレーム詰め直しますが、入れ物自体を作り直さないでください
	/// （参照を渡してあるので、別の vector に差し替えると宙に浮きます）。
	///
	/// **陣営で分けないでください。全員をここへ入れます。** 誰を殴れるかは
	/// `IHittable::GetTeam()` が決めます。一覧を分ける方式に戻すと、
	/// 攻撃の種類が増えるたびに「弾だけ味方に当たる」形の穴が開きます。
	/// </remarks>
	std::vector<IHittable*> hittables_;

	// スカイドーム
	std::unique_ptr<SkyDome> skyDome_;
	std::unique_ptr<EwanEngine::Model> skyDomeModel_; // スカイドーム用のモデル

	std::unique_ptr<EwanEngine::Skybox> skybox_;

	// グラウンド
	std::unique_ptr<Ground> ground_;
	std::unique_ptr<EwanEngine::Model> groundModel_;

	// キーボード入力
	EwanEngine::Input* input_ = nullptr;

	/// <summary>自機の機体ID</summary>
	static constexpr const char* kMobileSuitModelName = "OO_Frame";

	/// <summary>
	/// ウェーブ表。**敵の顔ぶれはここではなくJSONで決まります。**
	/// </summary>
	/// <remarks>
	/// 機体を増やすときにこのファイルへ手を入れる必要はありません。
	/// `resources/machines/` にJSONを置いて、ウェーブ表に機体IDを書けば出ます。
	/// </remarks>
	static constexpr const char* kWaveTablePath = "resources/waves/stage01.json";
};
