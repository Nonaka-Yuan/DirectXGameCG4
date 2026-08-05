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

	// プレイヤーモデルの生成
	playerModel_ = Model::CreateFromGLTF("OO_run");
	uint32_t defaultEnvHandle = TextureManager::GetInstance()->Load("resources/rostock_laage_airport_4k.dds");
	playerModel_->SetEnvironmentTexture(defaultEnvHandle);
	playerModel_->SetEnvironmentCoefficient(0.8f);

	// 自機の生成と初期化
	playerController_.Initialize(0);
	player_ = std::make_unique<Character>();
	player_->Initialize(playerModel_.get(), &playerController_, { 0.0f, 0.0f, 0.0f });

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

void GameScene::Update() {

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
	player_->DrawImGui("Player");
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

	// 移動入力の基準をカメラの向きに合わせる。
	// M1でロックオンを入れたら、ここを「自機→ロック対象」の向きに差し替えるだけで
	// EXVSの相対移動になる
	player_->SetMoveBasisYaw(followCamera_.GetYaw());

	// 自機の更新（内部でコントローラ→Locomotionの順に処理される）
	player_->Update(camera_);

	// カメラの更新
	if (isDebugCameraActive_) {
		debugCamera_.Update();
		camera_.matView = debugCamera_.GetViewMatrix();
		camera_.matProjection = debugCamera_.GetProjectionMatrix();
		camera_.TransferMatrix();
	} else {
		followCamera_.Update(playerController_.GetCommand());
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

	// 地面描画
	ground_->Draw(camera_);


	// 3Dモデル描画後処理
	Model::PostDraw();

	Sprite::PreDraw();
	Sprite::PostDraw();

#ifdef _DEBUG
	PrimitiveDrawer::GetInstance()->ExecuteDraw();
#endif

	Model::PreDraw();
	/*AxisIndicator::GetInstance()->Draw();*/
	Model::PostDraw();

}
