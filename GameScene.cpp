#include "GameScene.h"
#include "Skydome.h"
#include "Ground.h"
#include <EwanEngine/3D/AxisIndicator.h>
#include <fstream>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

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
	skybox_->Initialize("resources/rostock_laage_airport_4k.dds");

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

	uint32_t defaultEnvHandle = TextureManager::GetInstance()->Load("resources/rostock_laage_airport_4k.dds");

	// 自機の生成と初期化。モデルは Character が1体ずつ所有する
	playerController_.Initialize(0);
	player_ = std::make_unique<Character>();
	player_->Initialize(kMobileSuitModelName, &playerController_, { 0.0f, 0.0f, 0.0f });
	player_->GetModel()->SetEnvironmentTexture(defaultEnvHandle);
	player_->GetModel()->SetEnvironmentCoefficient(0.8f);

	// 弾のプール。撃てる機体にはこれを差しておく
	bullets_.Initialize();
	player_->SetBulletManager(&bullets_);

	// 敵の生成
	SpawnEnemies();
	for (auto& enemy : enemies_) {
		enemy->GetModel()->SetEnvironmentTexture(defaultEnvHandle);
		enemy->GetModel()->SetEnvironmentCoefficient(0.8f);
	}

	// ロックオンとHUD
	lockOn_.Initialize(player_.get());
	{
		std::vector<Character*> candidates;
		candidates.reserve(enemies_.size());
		for (auto& enemy : enemies_) {
			candidates.push_back(enemy.get());
		}
		lockOn_.SetCandidates(candidates);
	}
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
	// M1はロックオンとカメラの検証が目的なので、囲まれる配置にして
	// 「画面外の敵をどう把握するか」を確認できるようにする
	const Vector3 kSpawnPositions[kEnemyCount] = {
		{  35.0f, 0.0f,  45.0f },
		{ -50.0f, 0.0f,  20.0f },
		{  10.0f, 0.0f, -60.0f },
	};

	enemies_.reserve(kEnemyCount);
	enemyControllers_.reserve(kEnemyCount);

	for (int i = 0; i < kEnemyCount; ++i) {
		auto controller = std::make_unique<DummyController>();
		controller->Initialize(true, i * 40); // 同じ動きにならないよう位相をずらす

		auto enemy = std::make_unique<Character>();
		enemy->Initialize(kMobileSuitModelName, controller.get(), kSpawnPositions[i]);

		enemyControllers_.push_back(std::move(controller));
		enemies_.push_back(std::move(enemy));
	}
}

void GameScene::ApplyLockOnToPlayer() {
	if (lockOn_.HasTarget()) {
		// 前後左右をロック対象基準にし、機体は常に対象を向く（EXVSの相対移動）
		float yaw = lockOn_.GetTargetYaw();
		player_->SetMoveBasisYaw(yaw);
		player_->GetLocomotion().SetFacingOverride(true, yaw);
	} else {
		// 非ロック時はカメラ基準に戻し、向きは進行方向任せ
		player_->SetMoveBasisYaw(followCamera_.GetYaw());
		player_->GetLocomotion().SetFacingOverride(false);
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
		ImGui::Separator();
	}

	player_->DrawImGui("Player");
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

	// 敵の更新
	for (auto& enemy : enemies_) {
		enemy->Update(camera_);
	}

	// 弾は撃った機体より後に動かす（発射フレームの弾がその場に1フレーム留まらないように）
	bullets_.Update();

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

	// HUDはカメラ確定後に更新する（スクリーン座標がずれるため）
	battleHud_.Update(camera_, lockOn_);

	// 動作確認を兼ねた仮のブーストゲージ。M3以降でHP等と一緒にHUDへ移す想定
	{
		const Locomotion& locomotion = player_->GetLocomotion();
		float rate = locomotion.GetBoostRate();

		// EXVS流に、残量が減るほど色を寄せる
		Vector4 fillColor = (rate <= 0.0f) ? Vector4{ 1.0f, 0.2f, 0.2f, 0.9f }
			: (rate < 0.3f) ? Vector4{ 1.0f, 0.6f, 0.1f, 0.9f }
			: Vector4{ 0.3f, 0.8f, 1.0f, 0.9f };

		// 傾けて置くと Sprite では表現できないことがひと目で分かる
		Quad gauge = Quad::FromSkewedRect({ 40.0f, 620.0f }, { 320.0f, 22.0f }, 12.0f);
		ShapeDrawer::GetInstance()->DrawGauge(gauge, rate, fillColor);
	}

	PrimitiveDrawer::GetInstance()->SetCamera(&camera_);

	// スカイドームの更新
	skyDome_->Update();

	ground_->Update();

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

	Sprite::PreDraw();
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
