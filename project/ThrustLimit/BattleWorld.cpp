#include "BattleWorld.h"
#include "Skydome.h"
#include "Ground.h"
#include "Game/Sound/SoundPlayer.h"
#include <EwanEngine/3D/AxisIndicator.h>
#include <fstream>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// 機体に乗せる空の映り込みの強さ。
	///
	/// Object3d.PS ではライティング結果に environmentColor をそのまま加算しています。
	/// 以前の値(0.8)は HDR の空港HDRIを前提にしていましたが、
	/// 空を LDR のキューブマップに差し替えたので、そのままだと機体が青白く飛びます。
	/// 「背景と地続きに見える」程度の薄がけに留めるのが狙いです。
	constexpr float kEnvironmentCoefficient = 0.15f;
}

BattleWorld::BattleWorld() {
}

BattleWorld::~BattleWorld() {
}

void BattleWorld::Initialize() {
	debugCamera_.Initialize();
	camera_.Initialize();
	camera_.translation_.y = 10.0f;
	camera_.translation_.z = -50.0f;

	// テクスチャ読み込み
	uvCheckerHandle_ = TextureManager::GetInstance()->Load("resources/uvChecker.png");

	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(DefaultEnvironmentMapPath());

	// ライト初期化
	directionalLight_ = std::make_unique<DirectionalLight>();
	directionalLight_->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
	directionalLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f }; // 白色
	directionalLight_->data->direction = { 0.0f, -1.0f, 0.5f };
	directionalLight_->data->intensity = 1.0f; // 輝度
	Model::SetDefaultDirectionalLight(directionalLight_.get());

	pointLight_ = std::make_unique<PointLight>();
	pointLight_->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
	pointLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f }; // 白色
	pointLight_->data->position = { 0.0f, 2.0f, -3.0f }; 
	pointLight_->data->intensity = 0.0f; // 輝度
	pointLight_->data->radius = 10.0f;   // 届く距離
	pointLight_->data->decay = 1.0f;     // 減衰率
	Model::SetDefaultPointLight(pointLight_.get());

	spotLight_ = std::make_unique<SpotLight>();
	spotLight_->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
	spotLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f }; // 白色
	spotLight_->data->position = { 0.0f, 5.0f, -3.0f };
	spotLight_->data->intensity = 0.0f; // 輝度
	spotLight_->data->direction = { 0.0f, -1.0f, 0.0f }; // 下向き
	spotLight_->data->distance = 20.0f;   // 届く距離
	spotLight_->data->decay = 1.0f;       // 減衰率
	// 角度の設定 (ラジアンに変換してcosを計算)
	spotLight_->data->cosAngle = std::cos(30.0f * (std::numbers::pi_v<float> / 180.0f));
	spotLight_->data->cosFalloffStart = std::cos(20.0f * (std::numbers::pi_v<float> / 180.0f));
	spotLight_->data->active = 1;
	Model::SetDefaultSpotLight(spotLight_.get());

	uint32_t defaultEnvHandle = TextureManager::GetInstance()->Load(DefaultEnvironmentMapPath());

	// 自機の生成と初期化。モデルは Character が1体ずつ所有する
	playerController_.Initialize(0);
	player_ = std::make_unique<Character>();
	player_->Initialize(kMobileSuitModelName, &playerController_, Team::Player, { 0.0f, 0.0f, 0.0f });
	player_->GetModel()->SetEnvironmentTexture(defaultEnvHandle);
	player_->GetModel()->SetEnvironmentCoefficient(kEnvironmentCoefficient);

	// 弾のプール。撃てる機体にはこれを差しておく
	bullets_.Initialize();
	// フィールドの外へ出た弾を消させる。参照を渡すので fieldBounds_ より先に壊さないこと
	bullets_.SetFieldBounds(&fieldBounds_);
	player_->SetBulletManager(&bullets_);

	// 格闘の判定対象。入れ物は動かないので一度渡せば足りる。
	//
	// **全機に同じ hittables_ を渡します。** 誰を殴れるかは Team が決めるので、
	// 陣営ごとに一覧を分ける必要はありません（以前は敵専用の一覧を別に作っていましたが、
	// 弾のほうが同じ穴を持ったままになるので畳みました）。
	// 撃破済みは IsHittable が false を返すので、ここから外さなくても素通りします。
	player_->SetMeleeTargets(&hittables_);

	aiDirector_.Initialize();

	// **ここでは止めません。** 戦闘に入るのは `Reset()` を通ったときで、
	// あちらが `aiDirector_.Initialize()` を呼んで停止も解除します。
	// 落ち着いて自機を確かめたいときは Battle Debug の "Stop Enemy AI" を押してください

	// 被弾の火花と銃口フラッシュ。弾も格闘も Character::ApplyHit に合流するので、
	// 全機に同じものを差しておけば攻撃の種類を問わず出る
	sparks_.Initialize();
	bullets_.SetSparkEffect(&sparks_);
	player_->SetSparkEffect(&sparks_);

	// 撃破の爆発。火花と同じく全機で1つを共有する。
	// 大きさだけは機体ごと（MachineSpec::explosionScale）なので、ここでは差すだけ
	explosions_.Initialize();
	player_->SetExplosionEffect(&explosions_);

	// 自機のバーニア。敵のぶんは EnemySpawner が機体と一組で作ります。
	// バーニアを持たない機体（浮遊型など）は thrusterJoint が空なので、その場合は作りません
	if (!player_->GetSpec().thrusterJoint.empty()) {
		playerThruster_ = std::make_unique<ThrusterEffect>();
		// 技表と同じく参照キーで引く。既定は機体IDと同じなので既存機体の見え方は変わらない
		playerThruster_->Initialize(player_->GetSpec().effects);
		player_->SetThrusterEffect(playerThruster_.get());
	}

	// ウェーブ表。読めなくても組み込みの既定表で進むので、ここで止まりません
	waves_.Load(kWaveTablePath);
	waves_.Initialize();

	// 湧く範囲をフィールドに合わせる。**ここを揃え忘れると制限の外に湧きます**
	waves_.GetPlacement().fieldCenter = fieldBounds_.center;
	waves_.GetPlacement().fieldRadius = fieldBounds_.radius;

	// 敵のプール。**ウェーブ表から必要数を数えるので、表を書き換えても直す場所はありません。**
	// ここで .glb の読み込みとGPUリソースの確保が全部終わり、戦闘中には走りません
	{
		EnemySpawner::Wiring wiring;
		wiring.aiDirector = &aiDirector_;
		wiring.bullets = &bullets_;
		wiring.sparks = &sparks_;
		wiring.explosions = &explosions_;
		// 陣営で分けず全員入りを渡す。味方を殴らないのは Team が保証します。
		// これを渡さないと ResolveMeleeHit が即 return して、敵の格闘は一度も当たりません
		wiring.meleeTargets = &hittables_;
		wiring.environmentTexture = defaultEnvHandle;
		wiring.environmentCoefficient = kEnvironmentCoefficient;

		enemies_.Initialize(EnemySpawner::BuildPoolFromWaves(waves_), wiring);
	}

	// ロックオンとHUD
	lockOn_.Initialize(player_.get());
	RefreshTargets();
	battleHud_.Initialize();

	// 追従カメラ
	followCamera_.Initialize(&camera_);
	followCamera_.SetTarget(player_.get());

	// スカイドームの生成
	skyDome_ = std::make_unique<SkyDome>();
	skyDomeModel_ = Model::CreateFromOBJ("skyDome");
	skyDome_->Initialize(skyDomeModel_.get());

	// グラウンドの生成
	ground_ = std::make_unique<Ground>();
	ground_->Initialize();

	// フィールド制限のリング。判定は fieldBounds_ 側にあり、これは見た目だけ
	fieldLimitRing_.Initialize();

	// キーボード入力の初期化
	input_ = Input::GetInstance();

	// 軸方向のインジケーターを有効化
	AxisIndicator::GetInstance()->Initialize();
	AxisIndicator::GetInstance()->SetVisible(true);
	AxisIndicator::GetInstance()->SetTargetCamera(&camera_);

	PrimitiveDrawer::GetInstance()->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
	PrimitiveDrawer::GetInstance()->SetCamera(&camera_);

	// GPUへの転送を待つ
	GraphicsDevice::GetInstance()->WaitForGPU();
}

void BattleWorld::UpdateWave() {
	// 練習ではウェーブを動かしません。**的は `Reset` で並べたきり**で、
	// 倒れないので補充も片付けも要りません
	if (mode_ == Mode::Practice) {
		UpdateResult();
		return;
	}

	// ウェーブへ渡す状況。入れ物は使い回して、中身だけ詰め直す
	waveSituation_.aliveEnemies = enemies_.GetAliveCount();
	waveSituation_.isPlayerAlive = !player_->IsDefeated();
	waveSituation_.playerPosition = player_->GetWorldPosition();

	// 湧く場所を重ねないための「今いる場所」。自機も入れる
	waveSituation_.occupied.clear();
	waveSituation_.occupied.push_back(player_->GetWorldPosition());
	enemies_.CollectPositions(waveSituation_.occupied);

	const int waveIndexBefore = waves_.GetWaveIndex();
	waves_.Update(waveSituation_);

	// ウェーブが進んだ瞬間。**進んだかどうかは前後で見比べるしかありません**
	if (waves_.GetWaveIndex() != waveIndexBefore) {
		SoundPlayer::GetInstance()->Play("se_wave_start");
	}

	// ウェーブごとの攻撃権。**難易度はここで動きます**（個体の性能ではなく）。
	//
	// **ウェーブが変わったときだけ流し込みます。** 毎フレーム上書きすると、
	// ImGui でトークン数を動かしても次のフレームに書き戻されて調整できません
	if (appliedTokenWave_ != waves_.GetWaveIndex()) {
		appliedTokenWave_ = waves_.GetWaveIndex();
		aiDirector_.GetParameters().rangedTokens = waves_.GetRangedTokens();
		aiDirector_.GetParameters().meleeTokens = waves_.GetMeleeTokens();
	}

	bool changed = false;

	// 出撃。プールが足りないと false が返り、湧かないまま「敵0体」で
	// ウェーブが片付きます。数はウェーブ表から数えているので普通は起きません
	for (const SpawnRequest& request : waves_.GetSpawnRequests()) {
		if (enemies_.Spawn(request)) {
			changed = true;
		}
	}

	// 撃破された敵をプールへ返す。中で弾の誘導先から外しています
	if (enemies_.RecycleDefeated() > 0) {
		changed = true;
	}

	// 出入りがあったら対象一覧を作り直す。**生ポインタを配っているので必須です**
	if (changed) {
		RefreshTargets();
	}

	UpdateResult();
}

void BattleWorld::UpdateResult() {
	// 練習は終わりません。撃破されても自動で復帰します（的は倒れないので、
	// ここへ来るのは自分がフィールド外で事故ったときくらいですが、念のため）
	if (mode_ == Mode::Practice) {
		if (player_->IsDefeated()) {
			if (practiceReviveFrames_ <= 0) {
				// すぐ立たせると爆発の途中で復帰します。見えるぶんだけ待つ
				practiceReviveFrames_ = kPracticeReviveFrames;
			} else if (--practiceReviveFrames_ <= 0) {
				player_->Revive(kPlayerSpawn);
				RefreshTargets();
			}
		} else {
			practiceReviveFrames_ = 0;
		}
		return;
	}

	// 勝敗のルールは `WaveDirector` が持っています。ここでは読むだけです
	// （2箇所に書くと、片方だけ直して食い違います）
	switch (waves_.GetPhase()) {
	case WaveDirector::Phase::AllClear: result_ = Result::Clear;  break;
	case WaveDirector::Phase::Failed:   result_ = Result::Failed; break;
	default: break;
	}
}

void BattleWorld::SetUpPracticeDummies() {
	// プールが抱えている機体を1体ずつ。並びはプールの順（機体ID順）なので、
	// 実行のたびに入れ替わりません
	const std::vector<std::string> machineIds = enemies_.CollectMachineIds();
	if (machineIds.empty()) {
		return;
	}

	// 自機の正面に横一列。中心を揃えるので、種類が増えても真ん中に並びます
	const float span = kPracticeDummySpacing * static_cast<float>(machineIds.size() - 1);
	const float left = kPlayerSpawn.x - span * 0.5f;

	for (size_t i = 0; i < machineIds.size(); ++i) {
		SpawnRequest request;
		request.machineId = machineIds[i];
		request.position = {
			left + kPracticeDummySpacing * static_cast<float>(i),
			0.0f,
			kPlayerSpawn.z + kPracticeDummyDistance,
		};
		enemies_.Spawn(request);
	}

	// **出撃の後に立てること。** `Spawn` は中で `Character::Revive` を通り、
	// そこから `Status::Initialize()` が走って**この旗を倒します**。
	// 先に立てると、出撃した時点で消えます
	for (Character* dummy : enemies_.GetActiveMutable()) {
		dummy->GetStatus().SetInvulnerable(true);
	}

	RefreshTargets();
}

void BattleWorld::Reset(Mode mode, uint32_t waveSeed) {
	mode_ = mode;
	result_ = Result::None;
	practiceReviveFrames_ = 0;

	// 場に出ている敵を全部しまう。中で弾の誘導先からも外れ、噴射の粒も消えます
	enemies_.DespawnAll();
	bullets_.Clear();

	// 弾は alive=false で描画からも外れますが、**火花と爆発は自分の寿命まで残ります。**
	// 消さないと、やり直した直後の画面に前の戦闘の光が浮いたままになります
	sparks_.Clear();
	explosions_.Clear();
	if (playerThruster_) {
		playerThruster_->Clear();
	}

	waves_.Initialize(waveSeed);

	// ウェーブごとの攻撃権を、次のフレームで必ず流し込ませる
	appliedTokenWave_ = -1;
	aiDirector_.Initialize();
	aiDirector_.SetSuspended(false);

	// 自機。HP・ダウン値・弾数・出しかけの技まで全部戻ります
	player_->Revive(kPlayerSpawn);
	playerController_.SetEnabled(true);

	// カメラも戻す。**自機を戻した後に呼ぶこと**（注視点を今の位置へ置き直すため）。
	//
	// 続けて1回まわして、行列まで作り直しておきます。**`Reset` は値を戻すだけ**なので、
	// これが無いと最初の1フレームが前のカメラのまま描かれます
	// （空だけが映ったように見えます）
	followCamera_.Reset();
	followCamera_.Update(InputCommand{});

	// 生ポインタを配り直す。敵を全部しまった後なので必須
	RefreshTargets();

	// 練習は的を並べて終わり。ウェーブは一切動きません
	if (mode_ == Mode::Practice) {
		SetUpPracticeDummies();
	}

	// HUDのHPは目標値へ寄せる補間を持っています。戻さないと、
	// やり直した直後に前回の残量から回復していくアニメーションが出ます
	battleHud_.ResetCounters();

	// 音の「前フレーム」も戻す。持ち越すと、やり直した最初のフレームに
	// ロックや警告が鳴ります
	previousLockTarget_ = nullptr;
	wasRedLock_ = false;
	wasNearFieldLimit_ = false;

	fieldProximity_ = 0.0f;
}

void BattleWorld::RefreshTargets() {
	const std::vector<Character*>& active = enemies_.GetActive();

	// ロックオンは「生きている敵」だけを候補にする
	std::vector<Character*> candidates;
	candidates.reserve(active.size());
	for (Character* enemy : active) {
		if (!enemy->IsDefeated()) {
			candidates.push_back(enemy);
		}
	}
	lockOn_.SetCandidates(candidates);

	// 当たり判定は自機も含める。撃破済みは IsHittable が false を返すので、
	// ここから外さなくても弾は素通りする
	hittables_.clear();
	hittables_.reserve(active.size() + 1);
	hittables_.push_back(player_.get());
	for (Character* enemy : active) {
		hittables_.push_back(enemy);
	}
	bullets_.SetTargets(hittables_);
}

void BattleWorld::ResolveBodyCollisions() {
	if (!isBodyCollisionEnabled_) {
		return;
	}

	// 撃破された機体は外す。消えずにその場へ残る仕様なので、
	// 押し合いに残すと二度と退かない障害物になる
	bodyEntries_.clear();
	bodyOwners_.clear();

	auto add = [this](Character* character) {
		if (!character || character->IsDefeated()) {
			return;
		}
		BodyCollisionEntry entry;
		// 見た目の行列ではなく移動層の座標を使う。押し出しは移動層へ書き戻すので、
		// 同じものを読んで同じものへ返す形にしておく
		entry.position = character->GetLocomotion().GetPosition();
		entry.isMovable = true;
		bodyEntries_.push_back(entry);
		bodyOwners_.push_back(character);
	};

	add(player_.get());
	for (Character* enemy : enemies_.GetActive()) {
		add(enemy);
	}

	ResolveBodyOverlaps(bodyEntries_, bodyCollision_);

	for (size_t i = 0; i < bodyOwners_.size(); ++i) {
		bodyOwners_[i]->GetLocomotion().Push(bodyEntries_[i].push);
	}
}

void BattleWorld::ApplyFieldBounds() {
	fieldProximity_ = 0.0f;

	if (!isFieldBoundsEnabled_) {
		return;
	}

	auto apply = [this](Character* character, bool countsForRing) {
		if (!character) {
			return;
		}

		Locomotion& locomotion = character->GetLocomotion();
		FieldBoundsResult result = ResolveFieldBounds(locomotion.GetPosition(), fieldBounds_);

		// 撃破された機体もフィールド内に留めます。押し合いからは外していますが、
		// 外に置き去りにするとリングの向こうに死体が転がって見えます
		locomotion.Push(result.push);

		// 押し戻しだけだと速度が外を向いたまま残り、機体が外を向いて横滑りします
		if (result.touching) {
			locomotion.SlideVelocity(result.normal);
		}

		// リングの濃さは自機基準。敵が端に張り付いているだけで
		// 画面の反対側のリングが光り続けるのは邪魔なだけです
		if (countsForRing) {
			fieldProximity_ = (std::max)(fieldProximity_, result.proximity);
		}
		};

	apply(player_.get(), true);
	for (Character* enemy : enemies_.GetActive()) {
		apply(enemy, false);
	}
}

void BattleWorld::ApplyLockOnToPlayer() {
	if (lockOn_.HasTarget()) {
		// 前後左右をロック対象基準にする（EXVSの相対移動）。
		// 機体の向きは進行方向で決まる。対象の方向はステップの向き直りにだけ使う
		float yaw = lockOn_.GetTargetYaw();
		player_->SetMoveBasisYaw(yaw);
		player_->GetLocomotion().SetLockYaw(true, yaw);
	} else {
		// 非ロック時はカメラ基準に戻す
		player_->SetMoveBasisYaw(followCamera_.GetYaw());
		player_->GetLocomotion().SetLockYaw(false);
	}

	// 射撃の狙い先。赤ロック距離の外では誘導が切れる
	player_->SetAimTarget(lockOn_.GetTarget(), lockOn_.IsRedLock());
}

void BattleWorld::Update(bool acceptsInput) {
	// 入力を止めるのは「決着の直後に爆発を見せる」ための状態です。
	// **弾も爆発もパーティクルも動き続けます** — 止めるのは操作と思考だけ。
	// 自機は空の入力を渡すのではなくコントローラ側で伏せます（技の硬直は進んでほしいため）
	playerController_.SetEnabled(acceptsInput);
	// 練習の的は動きません。**思考を止めるだけ**なので、機体そのものは
	// 押し合いもフィールド制限も今までどおり効きます
	aiDirector_.SetSuspended(!acceptsInput || mode_ == Mode::Practice);

#ifdef _DEBUG
	// 「押した瞬間」は更新の中で読みます。DrawImGui は描画ごとに呼ばれるので、
	// 144Hzのモニタでは同じ押下を2〜3回拾って切り替わり直します
	if (input_->TriggerKey(DIK_F1)) {
		isDebugCameraActive_ = !isDebugCameraActive_;
	}
#endif


	// 積み荷を空にするのはフレームの先頭。こうしておくと Update / Draw の
	// どちらから DrawGauge を呼んでも同じフレームでまとめて描かれる
	ShapeDrawer::GetInstance()->Reset();

	// 音の毎フレーム処理は main へ移しました。
	// **戦場が動いていない画面（タイトル・結果メニュー）でも回す必要がある**ためです
	// （鳴り終わったボイスの片付けと、BGMのフェード）。
	//
	// 距離の基準はカメラです。**自機ではありません** — 見えている場所と音の大きさを
	// 合わせるため（カメラは自機の後ろにあるので、少し離れたぶんだけ全体が小さくなります）
	SoundPlayer::GetInstance()->SetListener(camera_.translation_);


	// ロック対象の選定・切り替え（前フレームのカメラで画面中心からの角度を測る）
	lockOn_.Update(playerController_.GetCommand(), camera_);

	// ロックの音。**自機の画面の話なので距離は付けません**（Play であって PlayAt ではない）。
	// 「変わったフレーム」は外から見えないので、前フレームと見比べて拾います
	{
		SoundPlayer* sound = SoundPlayer::GetInstance();
		const Character* target = lockOn_.GetTarget();
		if (target != previousLockTarget_ && target != nullptr) {
			sound->Play("se_lock_change");
		}
		previousLockTarget_ = target;

		// 赤ロックは入った瞬間だけ。**出たり入ったりで鳴り続けないよう、立ち上がりだけ**
		const bool isRedLock = lockOn_.IsRedLock();
		if (isRedLock && !wasRedLock_) {
			sound->Play("se_lock_red");
		}
		wasRedLock_ = isRedLock;
	}

	// 移動基準と機体の向きにロック状況を反映する
	ApplyLockOnToPlayer();

	// 自機の更新（内部でコントローラ→Locomotionの順に処理される）
	player_->Update(camera_);

	// ウェーブを進めて、出撃と撃破後の片付けをする。
	// **敵を動かす前に呼びます。** 湧いた敵をそのフレームのうちに動かさないと、
	// 1フレームだけ棒立ちの姿が出ます。
	// 決着がついた後は進めません（次のウェーブが湧いてきます）
	if (result_ == Result::None) {
		UpdateWave();
	}

	// 期限切れの攻撃権を回収してから、敵に状況を配る
	aiDirector_.Update();
	enemies_.UpdateAI(player_.get(), lockOn_.GetParameters().redLockDistance);

	// 敵の更新
	enemies_.Update(camera_);

	// 重なりを押し離すのは全機が動いた後。カメラより前でないと、
	// 重なったままの座標で組んだ暴れた向きが1フレーム画面に出る
	ResolveBodyCollisions();

	// フィールドの外へ出た機体を戻すのは押し合いの**後**。
	// 逆にすると、壁際で重なった2機を押し離す処理が最後に効いて外へ突き飛ばします
	ApplyFieldBounds();

	// 噴射のパーティクルを進める。機体が噴射の指示を出した後に回す。
	// 中でコンピュートシェーダを積むが、コマンドリストはフレームをまたいで
	// 開いたままなので Update から呼んで問題ない
	if (playerThruster_) {
		playerThruster_->Update();
	}
	enemies_.UpdateThrusters();

	// 火花は当たったフレームに積まれるので、弾と機体を動かした後に進める
	sparks_.Update();
	// 爆発は時間差で出るものを持つので、撃破されたフレームの後も進め続ける必要がある
	explosions_.Update();

	// 弾は撃った機体より後に動かす（発射フレームの弾がその場に1フレーム留まらないように）
	bullets_.Update();

	// 撃破された敵をロック候補から外す。
	//
	// 「弾が当たったフレームだけ」で見ていたときは、**格闘で倒した相手が候補に残り続けました**
	// （格闘の判定は ActionSystem が自分で解決するので、弾のヒット数には出てこない）。
	// 倒した手段を数えるのをやめて、候補に撃破済みが混ざっていないかだけを見ます。
	// 相手は最大でも数体なので、毎フレーム覗いても安く済みます
	bool hasDefeatedCandidate = false;
	for (const Character* candidate : lockOn_.GetCandidates()) {
		if (candidate && candidate->IsDefeated()) {
			hasDefeatedCandidate = true;
			break;
		}
	}
	if (hasDefeatedCandidate) {
		RefreshTargets();
	}

	// カメラの更新
	if (isDebugCameraActive_) {
		debugCamera_.Update();
		camera_.matView = debugCamera_.GetViewMatrix();
		camera_.matProjection = debugCamera_.GetProjectionMatrix();
		camera_.TransferMatrix();
	} else {
		followCamera_.SetLockTarget(lockOn_.GetTarget());
		followCamera_.Update(playerController_.GetCommand());
	}

	// HUDはカメラ確定後に更新する（スクリーン座標がずれるため）。
	// ゲージも数字もこの中で積まれる。UIを足すときは BattleHud 側に書くこと
	// 操作説明をどちらの絵で出すか。**HUDには入力を読ませません**（UIが機体の操作系に
	// 紐づいてしまうため）。最後に触ったデバイスをここで流し込むだけにします
	battleHud_.SetUsesGamepad(playerController_.GetLastDevice() == InputDevice::Gamepad);

	battleHud_.Update(camera_, lockOn_, player_.get());

	PrimitiveDrawer::GetInstance()->SetCamera(&camera_);

	// スカイドームの更新
	skyDome_->Update();

	ground_->Update();

	// リングは判定の後で。ApplyFieldBounds が詰めた proximity をそのまま濃さにする
	fieldLimitRing_.Update(fieldBounds_, fieldProximity_);

	// 外へ出かかった警告。**入った瞬間だけ**（越えているあいだ鳴り続けると耳障りです。
	// 出たり入ったりの往復も、表の cooldownFrames が抑えます）
	if (fieldProximity_ >= kFieldWarningProximity && !wasNearFieldLimit_) {
		SoundPlayer::GetInstance()->Play("se_field_warning");
	}
	wasNearFieldLimit_ = (fieldProximity_ >= kFieldWarningProximity);

}

void BattleWorld::Draw() {

	PrimitiveDrawer::GetInstance()->Reset();

	// 3Dモデル描画前処理
	Model::PreDraw();

	skybox_->Draw(camera_);
	/*skyDome_->Draw(camera_);*/

	// 自機描画
	player_->Draw(camera_);

	// 敵描画
	enemies_.Draw(camera_);

	// 弾
	bullets_.Draw(camera_);

	// 地面描画
	ground_->Draw(camera_);


	// 3Dモデル描画後処理
	Model::PostDraw();

	// フィールド制限のリング。地面の上に加算で乗せるので、地面を描いた後・
	// 他の加算エフェクトより前に置く。
	// Object3d は深度を書く（ビームの筒のパイプラインと違う）ので、後ろに回すと
	// リングの帯の上に来たエフェクトが欠けます
	fieldLimitRing_.Draw(camera_);

	// 加算合成のものは不透明を描いた後にまとめて。深度テストはONなので機体に隠れ、
	// 深度は書かないので互いを消さない
	if (playerThruster_) {
		playerThruster_->Draw(camera_);
	}
	enemies_.DrawThrusters(camera_);
	bullets_.DrawBeams(camera_);
	sparks_.Draw(camera_);
	explosions_.Draw(camera_);

	Sprite::PreDraw();
	// HUDは3段。枠の絵 → ゲージの中身 → ロックオン枠と数字。
	// ゲージの中身は ShapeDrawer 側にあるので、枠を先に敷かないと中身が隠れる
	battleHud_.DrawConsoles();
	ShapeDrawer::GetInstance()->ExecuteDraw();
	battleHud_.Draw();
	Sprite::PostDraw();

#ifdef _DEBUG
	PrimitiveDrawer::GetInstance()->ExecuteDraw();
#endif

	Model::PreDraw();
	/*AxisIndicator::GetInstance()->Draw();*/
	Model::PostDraw();

}

void BattleWorld::DrawImGui() {
#ifdef _DEBUG

	ImGui::Begin("Scene Debug");

	// DirectionalLight の調整
	if (ImGui::CollapsingHeader("Directional Light")) {
		ImGui::ColorEdit4("Light Color", &directionalLight_->data->color.x);

		ImGui::DragFloat3("Light Direction", &directionalLight_->data->direction.x, 0.01f, -1.0f, 1.0f);

		// 輝度の調整
		ImGui::DragFloat("Light Intensity", &directionalLight_->data->intensity, 0.01f, 0.0f, 10.0f);
	}

	if (ImGui::CollapsingHeader("Point Light")) {
		// 色の変更 (RGBのみ変更させるため ColorEdit3 を使用)
		ImGui::ColorEdit3("Point Color", &pointLight_->data->color.x);

		// 位置の変更
		ImGui::DragFloat3("Point Position", &pointLight_->data->position.x, 0.1f);

		// 輝度、到達距離、減衰率の調整
		ImGui::DragFloat("Point Intensity", &pointLight_->data->intensity, 0.01f, 0.0f, 10.0f);
		ImGui::DragFloat("Point Radius", &pointLight_->data->radius, 0.1f, 0.0f, 100.0f);
		ImGui::DragFloat("Point Decay", &pointLight_->data->decay, 0.01f, 0.0f, 10.0f);
	}

	if (ImGui::CollapsingHeader("Spot Light")) {
		// 有効/無効の切り替え
		bool isActive = spotLight_->data->active != 0;
		if (ImGui::Checkbox("Active", &isActive)) {
			spotLight_->data->active = isActive ? 1 : 0;
		}

		ImGui::ColorEdit3("Spot Color", &spotLight_->data->color.x);
		ImGui::DragFloat3("Spot Position", &spotLight_->data->position.x, 0.1f);
		ImGui::DragFloat3("Spot Direction", &spotLight_->data->direction.x, 0.01f, -1.0f, 1.0f);
		ImGui::DragFloat("Spot Intensity", &spotLight_->data->intensity, 0.01f, 0.0f, 10.0f);
		ImGui::DragFloat("Spot Distance", &spotLight_->data->distance, 0.1f, 0.0f, 100.0f);
		ImGui::DragFloat("Spot Decay", &spotLight_->data->decay, 0.01f, 0.0f, 10.0f);

		// 角度の調整 (度数法で操作して、ラジアンのcosに変換)
		static float angleDegree = 30.0f;        // 外側
		static float falloffDegree = 20.0f;      // 内側

		bool isAngleChanged = false;
		isAngleChanged |= ImGui::SliderFloat("Spot Angle (Outer)", &angleDegree, 0.0f, 90.0f);
		isAngleChanged |= ImGui::SliderFloat("Spot Falloff (Inner)", &falloffDegree, 0.0f, angleDegree);

		if (isAngleChanged) {
			spotLight_->data->cosAngle = std::cos(angleDegree * (std::numbers::pi_v<float> / 180.0f));
			spotLight_->data->cosFalloffStart = std::cos(falloffDegree * (std::numbers::pi_v<float> / 180.0f));
		}
	}

	ImGui::End();

	// 移動の手触りを実行中に詰めるためのパネル
	ImGui::Begin("Battle Debug");

	// 折りたたまずに常時見える要約。1v多数では「今どれを見ているか」が
	// 分からなくなるのが一番デバッグしづらい
	{
		Vector3 playerPos = player_->GetWorldPosition();
		ImGui::Text("Player : (%.1f, %.1f, %.1f)", playerPos.x, playerPos.y, playerPos.z);

		if (lockOn_.HasTarget()) {
			BattleHud::ScreenPoint point = BattleHud::WorldToScreen(lockOn_.GetTarget()->GetCenterPosition(), camera_);
			ImGui::Text("Target : dist %.1f  %s  %s",
				lockOn_.GetTargetDistance(),
				lockOn_.IsRedLock() ? "RED" : "GREEN",
				point.isVisible ? "on-screen" : "OFF-SCREEN");
		} else {
			ImGui::TextDisabled("Target : none");
		}
		battleHud_.DrawImGui();
		bullets_.DrawImGui();

		// バーニアの噴射。読み込み済みの機体ごとに並ぶ（Save でJSONへ書き戻せる）
		ThrusterTable::DrawImGui();

		// 銃口の位置。**触るとその場で本物の弾に効きます**（技表は全個体で共有）。
		// 球を見たい機体は Enemy N / Player の "Show Muzzle" を入れてください
		ActionTable::DrawImGui();
		sparks_.DrawImGui();
		explosions_.DrawImGui();

		// --- 爆発の見た目を詰めるための一時的な発生ボタン ---------------------
		//
		// TEMP: 調整が終わったらこのブロックごと消してください。
		//       ゲームの挙動には一切関わりません（Spawn を叩くだけ）。
		//
		// 位置は**カメラ基準**です。自機の向きを基準にすると、自機が振り向いた瞬間に
		// 爆発が画面外へ回り込んで見失います。カメラ基準なら常に画面の同じ場所に出ます。
		{
			ImGui::SeparatorText("Explosion Test (temporary)");

			if (ImGui::Button("Spawn Explosion")) {
				// カメラの向きの逆＝「自機の手前（カメラ側）」。
				// 自機の向きを基準にすると、自機が振り向いた瞬間に爆発が回り込んで見失う
				float yaw = followCamera_.GetYaw();
				Vector3 forward = { std::sin(yaw), 0.0f, std::cos(yaw) };

				Vector3 position = player_->GetCenterPosition();
				position -= forward * explosionTestBack_;
				position.y += explosionTestHeight_;

				explosions_.Spawn(position, explosionTestScale_);
			}
			// **DragFloat3 は使いません。** このImGuiウィンドウは画面幅より広く、右側が
			// 画面外へはみ出しているので、3つ並べると3つ目が見えなくなります。
			// 1フィールドずつなら幅に依存せず必ず見えます。
			ImGui::TextDisabled("behind the player, toward the camera");

			// このImGuiウィンドウは画面幅より広く、右側が画面外へはみ出しています。
			// ImGui はラベルを項目の**右**に描くので、既定の幅のままだとラベルが読めません。
			// 幅を狭めてラベルを画面内へ引き戻します
			ImGui::PushItemWidth(150.0f);
			ImGui::DragFloat("Back Distance", &explosionTestBack_, 0.1f, -40.0f, 40.0f);
			ImGui::DragFloat("Height", &explosionTestHeight_, 0.1f, -20.0f, 40.0f);
			ImGui::DragFloat("Scale", &explosionTestScale_, 0.01f, 0.05f, 4.0f);
			ImGui::PopItemWidth();
		}

		// 機体同士の押し合い。重なりを許すとロック方向が反転してカメラが暴れる
		if (ImGui::CollapsingHeader("Body Collision")) {
			ImGui::Checkbox("Enabled", &isBodyCollisionEnabled_);
			ImGui::DragFloat("Radius", &bodyCollision_.radius, 0.1f, 0.0f, 30.0f);
			ImGui::DragFloat("Height", &bodyCollision_.height, 0.1f, 0.0f, 60.0f);
			ImGui::SliderFloat("Push Rate", &bodyCollision_.pushRate, 0.0f, 1.0f);
			ImGui::DragInt("Iterations", &bodyCollision_.iterations, 0.1f, 1, 8);
			ImGui::Text("Bodies : %d", static_cast<int>(bodyEntries_.size()));
		}

		// フィールド制限。Radius を動かすとリングの見た目もその場で追従する
		if (ImGui::CollapsingHeader("Field Bounds")) {
			ImGui::Checkbox("Enabled", &isFieldBoundsEnabled_);
			ImGui::DragFloat("Radius", &fieldBounds_.radius, 1.0f, 10.0f, 2000.0f);
			ImGui::DragFloat("Character Radius", &fieldBounds_.characterRadius, 0.1f, 0.0f, 30.0f);
			ImGui::DragFloat("Warn Margin", &fieldBounds_.warnMargin, 1.0f, 0.0f, 500.0f);
			ImGui::DragFloat3("Center", &fieldBounds_.center.x, 1.0f);
			ImGui::Text("Proximity : %.2f", fieldProximity_);

			// 自機が今どのくらい外側にいるか。半径を決めるときの目安
			Vector3 toPlayer = player_->GetLocomotion().GetPosition() - fieldBounds_.center;
			toPlayer.y = 0.0f;
			ImGui::Text("Player Dist : %.1f", Length(toPlayer));

			fieldLimitRing_.DrawImGui();
		}

		// 数値を詰めるときに一番使うので、折りたたみの外に出しておく
		ImGui::SeparatorText("Debug");
		aiDirector_.DrawPauseButton();

		// 自分から被弾側の挙動を叩いて確かめる用
		ImGui::SeparatorText("Damage Test (self)");
		if (ImGui::Button("Stagger")) {
			HitInfo hit;
			hit.damage = 75.0f;
			hit.downValue = 2.0f;
			hit.reaction = HitReaction::Stagger;
			hit.direction = { std::sin(followCamera_.GetYaw()), 0.0f, std::cos(followCamera_.GetYaw()) };
			player_->ApplyHit(hit);
		}
		ImGui::SameLine();
		if (ImGui::Button("Force Down")) {
			HitInfo hit;
			hit.damage = 75.0f;
			hit.downValue = 5.0f;
			hit.reaction = HitReaction::Down;
			hit.direction = { std::sin(followCamera_.GetYaw()), 0.0f, std::cos(followCamera_.GetYaw()) };
			player_->ApplyHit(hit);
		}
		ImGui::SameLine();
		if (ImGui::Button("Revive")) {
			// HPだけ戻しても Locomotion が Defeated のままで動けないので、
			// 復帰は必ず Character::Revive を通す
			player_->Revive();
		}

		ImGui::Separator();
	}

	aiDirector_.DrawImGui();

	player_->DrawImGui("Player");

	// ウェーブの進行とプールの中身。個体ごとのAIもこの中に並ぶ
	waves_.DrawImGui();

	// プールの中身。デバッグ用スポーンは自機の正面へ出すので、位置と向きを渡す。
	// 出入りがあったら対象一覧を作り直す（生ポインタを配っているので必須）
	if (enemies_.DrawImGui(player_->GetWorldPosition(), followCamera_.GetYaw()) > 0) {
		RefreshTargets();
	}

	lockOn_.DrawImGui();
	followCamera_.DrawImGui();
	ImGui::End();

	//ImGui::Begin("Material Debug");
	//if (ImGui::CollapsingHeader("Player Material")) {
	//	// 現在の shininess を取得
	//	float shininess = playerModel_->GetShininess();

	//	// スライダーで 0.0 ~ 128.0 まで動かせるようにする
	//	if (ImGui::SliderFloat("Shininess", &shininess, 0.0f, 50.0f)) {
	//		playerModel_->SetShininess(shininess);
	//	}
	//}
	//ImGui::End();

#endif
}
