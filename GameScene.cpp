#include "GameScene.h"
#include "Skydome.h"
#include "Ground.h"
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

GameScene::GameScene() {
}

GameScene::~GameScene() {
}

void GameScene::Initialize() {
	debugCamera_.Initialize();
	camera_.Initialize();
	camera_.translation_.y = 10.0f;
	camera_.translation_.z = -50.0f;

	// テクスチャ読み込み
	uvCheckerHandle_ = TextureManager::GetInstance()->Load("resources/uvChecker.png");

	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(kDefaultEnvironmentMapPath);

	// ライト初期化
	directionalLight_ = std::make_unique<DirectionalLight>();
	directionalLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
	directionalLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f }; // 白色
	directionalLight_->data->direction = { 0.0f, -1.0f, 0.5f };
	directionalLight_->data->intensity = 1.0f; // 輝度
	Model::SetDefaultDirectionalLight(directionalLight_.get());

	pointLight_ = std::make_unique<PointLight>();
	pointLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
	pointLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f }; // 白色
	pointLight_->data->position = { 0.0f, 2.0f, -3.0f }; 
	pointLight_->data->intensity = 0.0f; // 輝度
	pointLight_->data->radius = 10.0f;   // 届く距離
	pointLight_->data->decay = 1.0f;     // 減衰率
	Model::SetDefaultPointLight(pointLight_.get());

	spotLight_ = std::make_unique<SpotLight>();
	spotLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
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

	uint32_t defaultEnvHandle = TextureManager::GetInstance()->Load(kDefaultEnvironmentMapPath);

	// 自機の生成と初期化。モデルは Character が1体ずつ所有する
	playerController_.Initialize(0);
	player_ = std::make_unique<Character>();
	player_->Initialize(kMobileSuitModelName, &playerController_, { 0.0f, 0.0f, 0.0f });
	player_->GetModel()->SetEnvironmentTexture(defaultEnvHandle);
	player_->GetModel()->SetEnvironmentCoefficient(kEnvironmentCoefficient);

	// 弾のプール。撃てる機体にはこれを差しておく
	bullets_.Initialize();
	// フィールドの外へ出た弾を消させる。参照を渡すので fieldBounds_ より先に壊さないこと
	bullets_.SetFieldBounds(&fieldBounds_);
	player_->SetBulletManager(&bullets_);

	// 格闘の判定対象。入れ物は動かないので一度渡せば足りる。
	// 自機は全員を殴れる（撃破済みは IsHittable が false を返すので素通りする）
	player_->SetMeleeTargets(&hittables_);

	// 敵が殴る相手は自機だけにします。
	//
	// 全員入りの hittables_ を渡すと、**敵同士が殴り合います**。
	// 敵は自機へ収束してくるので、突進格闘の判定球（前方3.4・半径3.2）の中に
	// 別の敵がいる状態が普通に起きるためです。
	// 弾のほうは owner しか見ていないので同じ穴が残っていますが、そちらは既存の挙動です。
	enemyMeleeTargets_.clear();
	enemyMeleeTargets_.push_back(player_.get());

	aiDirector_.Initialize();

	// 起動直後は敵を止めておく。自機の挙動を落ち着いて確認できるようにするため。
	// 戦闘を確かめたくなったら Battle Debug の "Resume Enemy AI" を押す
	aiDirector_.SetPaused(true);

	// 敵の生成
	SpawnEnemies();
	for (auto& enemy : enemies_) {
		enemy->GetModel()->SetEnvironmentTexture(defaultEnvHandle);
		enemy->GetModel()->SetEnvironmentCoefficient(kEnvironmentCoefficient);

		// これを渡さないと ResolveMeleeHit が即 return するので、
		// 敵の格闘は**一度も当たりません**（Mark.09 の Rush がそうなっていました）
		enemy->SetMeleeTargets(&enemyMeleeTargets_);
	}

	// バーニアの噴射。機体1機につき1つ作って差す。
	// 設定は機体名で引くので、敵が別の機体になってもここは変えなくて済む
	{
		auto attach = [this](Character* character) {
			// バーニアを持たない機体（浮遊型など）は thrusterJoint が空。
			// GPUParticle は1つにつきエミッターを1本確保するので、出さないなら作らない
			if (character->GetSpec().thrusterJoint.empty()) {
				return;
			}

			auto effect = std::make_unique<ThrusterEffect>();
			effect->Initialize(character->GetModelName());
			character->SetThrusterEffect(effect.get());
			thrusters_.push_back(std::move(effect));
		};

		attach(player_.get());
		for (auto& enemy : enemies_) {
			attach(enemy.get());
		}
	}

	// 被弾の火花と銃口フラッシュ。弾も格闘も Character::ApplyHit に合流するので、
	// 全機に同じものを差しておけば攻撃の種類を問わず出る
	sparks_.Initialize();
	bullets_.SetSparkEffect(&sparks_);
	player_->SetSparkEffect(&sparks_);
	for (auto& enemy : enemies_) {
		enemy->SetSparkEffect(&sparks_);
	}

	// 撃破の爆発。火花と同じく全機で1つを共有する。
	// 大きさだけは機体ごと（MachineSpec::explosionScale）なので、ここでは差すだけ
	explosions_.Initialize();
	player_->SetExplosionEffect(&explosions_);
	for (auto& enemy : enemies_) {
		enemy->SetExplosionEffect(&explosions_);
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

	PrimitiveDrawer::GetInstance()->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
	PrimitiveDrawer::GetInstance()->SetCamera(&camera_);

	// GPUへの転送を待つ
	DirectXCommon::GetInstance()->WaitForGPU();
}

void GameScene::SpawnEnemies() {
	// 機体は1体ずつ指定します。技表もAI表も寸法も**すべて機体名で引く**ので、
	// 敵の種類を混ぜてもここ以外に手を入れる場所はありません。
	//
	// M1はロックオンとカメラの検証が目的なので、囲まれる配置にして
	// 「画面外の敵をどう把握するか」を確認できるようにしています
	struct EnemySpawn {
		const char* modelName;
		Vector3 position;
	};

	const EnemySpawn kSpawns[kEnemyCount] = {
		{ kMobileSuitModelName, {  35.0f, 0.0f,  45.0f } },
		{ kDroneModelName,      { -50.0f, 0.0f,  20.0f } },
		{ kDroneModelName,      {  10.0f, 0.0f, -60.0f } },
	};

	enemies_.reserve(kEnemyCount);
	enemyControllers_.reserve(kEnemyCount);

	for (int i = 0; i < kEnemyCount; ++i) {
		const EnemySpawn& spawn = kSpawns[i];

		auto controller = std::make_unique<AIController>();
		// 種を変えて、同じ抽選結果で全員が揃って動かないようにする
		controller->Initialize(&aiDirector_, AIBehaviorTable::Acquire(spawn.modelName),
			1234u + static_cast<uint32_t>(i) * 977u);

		auto enemy = std::make_unique<Character>();
		enemy->Initialize(spawn.modelName, controller.get(), spawn.position);
		enemy->SetBulletManager(&bullets_);

		enemyControllers_.push_back(std::move(controller));
		enemies_.push_back(std::move(enemy));
	}
}

void GameScene::UpdateEnemyAI() {
	const Vector3 playerCenter = player_->GetCenterPosition();
	const bool playerAlive = !player_->IsDefeated();

	for (size_t i = 0; i < enemies_.size(); ++i) {
		Character* enemy = enemies_[i].get();
		AIController* controller = enemyControllers_[i].get();

		// 移動基準を自機の方向に合わせる。これで AIController の move.y が
		// 「自機へ寄る」、move.x が「自機を中心に回り込む」になる。
		// 自機のロックオン相対移動と同じ仕組みで、Locomotion 側は何も変わらない
		Vector3 toPlayer = playerCenter - enemy->GetWorldPosition();
		float yaw = std::atan2(toPlayer.x, toPlayer.z);
		enemy->SetMoveBasisYaw(yaw);
		// ステップの向き直り用。自機の方向を教えておく
		enemy->GetLocomotion().SetLockYaw(true, yaw);

		// 射撃の狙い先。赤ロック距離の外では誘導が切れるのは自機と同じ条件
		toPlayer.y = 0.0f;
		bool isRedLock = Length(toPlayer) <= lockOn_.GetParameters().redLockDistance;
		enemy->SetAimTarget(playerAlive ? player_.get() : nullptr, isRedLock);

		AISituation situation;
		situation.selfPosition = enemy->GetWorldPosition();
		situation.targetPosition = playerCenter;
		situation.hasTarget = playerAlive;
		situation.boostRate = enemy->GetLocomotion().GetBoostRate();
		situation.isActionLocked = enemy->GetLocomotion().IsActionLocked();
		situation.isDefeated = enemy->IsDefeated();
		controller->SetSituation(situation);
	}
}

void GameScene::RefreshTargets() {
	// ロックオンは「生きている敵」だけを候補にする
	std::vector<Character*> candidates;
	candidates.reserve(enemies_.size());
	for (auto& enemy : enemies_) {
		if (!enemy->IsDefeated()) {
			candidates.push_back(enemy.get());
		}
	}
	lockOn_.SetCandidates(candidates);

	// 当たり判定は自機も含める。撃破済みは IsHittable が false を返すので、
	// ここから外さなくても弾は素通りする
	hittables_.clear();
	hittables_.reserve(enemies_.size() + 1);
	hittables_.push_back(player_.get());
	for (auto& enemy : enemies_) {
		hittables_.push_back(enemy.get());
	}
	bullets_.SetTargets(hittables_);
}

void GameScene::ResolveBodyCollisions() {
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
	for (auto& enemy : enemies_) {
		add(enemy.get());
	}

	ResolveBodyOverlaps(bodyEntries_, bodyCollision_);

	for (size_t i = 0; i < bodyOwners_.size(); ++i) {
		bodyOwners_[i]->GetLocomotion().Push(bodyEntries_[i].push);
	}
}

void GameScene::ApplyFieldBounds() {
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
	for (auto& enemy : enemies_) {
		apply(enemy.get(), false);
	}
}

void GameScene::ApplyLockOnToPlayer() {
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

void GameScene::Update() {

	// 積み荷を空にするのはフレームの先頭。こうしておくと Update / Draw の
	// どちらから DrawGauge を呼んでも同じフレームでまとめて描かれる
	ShapeDrawer::GetInstance()->Reset();

	Audio::GetInstance()->Update();

#ifdef _DEBUG

	if (input_->TriggerKey(DIK_F1)) {
		isDebugCameraActive_ = !isDebugCameraActive_;
	}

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

		// バーニアの噴射。読み込み済みの機体ごとに並ぶ
		ThrusterTable::DrawImGui();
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

	// 敵のAIは「今どの帯にいて何を選んだか」が見えないと調整できない
	for (size_t i = 0; i < enemies_.size(); ++i) {
		std::string label = "Enemy " + std::to_string(i);
		enemyControllers_[i]->DrawImGui((label + " AI").c_str());
		enemies_[i]->DrawImGui(label.c_str());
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

	// ロック対象の選定・切り替え（前フレームのカメラで画面中心からの角度を測る）
	lockOn_.Update(playerController_.GetCommand(), camera_);

	// 移動基準と機体の向きにロック状況を反映する
	ApplyLockOnToPlayer();

	// 自機の更新（内部でコントローラ→Locomotionの順に処理される）
	player_->Update(camera_);

	// 期限切れの攻撃権を回収してから、敵に状況を配る
	aiDirector_.Update();
	UpdateEnemyAI();

	// 敵の更新
	for (auto& enemy : enemies_) {
		enemy->Update(camera_);
	}

	// 重なりを押し離すのは全機が動いた後。カメラより前でないと、
	// 重なったままの座標で組んだ暴れた向きが1フレーム画面に出る
	ResolveBodyCollisions();

	// フィールドの外へ出た機体を戻すのは押し合いの**後**。
	// 逆にすると、壁際で重なった2機を押し離す処理が最後に効いて外へ突き飛ばします
	ApplyFieldBounds();

	// 噴射のパーティクルを進める。機体が噴射の指示を出した後に回す。
	// 中でコンピュートシェーダを積むが、コマンドリストはフレームをまたいで
	// 開いたままなので Update から呼んで問題ない
	for (auto& thruster : thrusters_) {
		thruster->Update();
	}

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
	battleHud_.Update(camera_, lockOn_, player_.get());

	PrimitiveDrawer::GetInstance()->SetCamera(&camera_);

	// スカイドームの更新
	skyDome_->Update();

	ground_->Update();

	// リングは判定の後で。ApplyFieldBounds が詰めた proximity をそのまま濃さにする
	fieldLimitRing_.Update(fieldBounds_, fieldProximity_);

}

void GameScene::Draw() {

	PrimitiveDrawer::GetInstance()->Reset();

	// 3Dモデル描画前処理
	Model::PreDraw();

	skybox_->Draw(camera_);
	/*skyDome_->Draw(camera_);*/

	// 自機描画
	player_->Draw(camera_);

	// 敵描画
	for (auto& enemy : enemies_) {
		enemy->Draw(camera_);
	}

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
	for (auto& thruster : thrusters_) {
		thruster->Draw(camera_);
	}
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
