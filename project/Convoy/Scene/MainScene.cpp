#include "MainScene.h"

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;

namespace {
	/// <summary>起動時に読むステージ。エディタの保存先の初期値と同じ</summary>
	constexpr const char* kStagePath = "resources/stages/stage01.json";
}

void MainScene::Initialize() {
	camera_.Initialize();
	camera_.translation_ = { 0.0f, 1.0f, -30.0f };
	camera_.UpdateMatrix();
	camera_.TransferMatrix();
	
	directionalLight_ = std::make_unique<DirectionalLight>();
	directionalLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
	directionalLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
	directionalLight_->data->direction = { 0.3f, -1.0f, 0.5f };
	directionalLight_->data->intensity = 1.0f;
	Model::SetDefaultDirectionalLight(directionalLight_.get());

	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(DefaultEnvironmentMapPath());

	// ステージのファイルが無ければ、空のステージ（一番下の段だけ床）で始まる
	stage_.Initialize();
	stage_.Load(kStagePath);

	player_.Initialize();
	enemies_.Initialize();
#ifdef _DEBUG
	editor_.SetEnemyTypes(enemies_.GetTypeNames());
#endif
	RestartStage(true);
}

void MainScene::RestartStage(bool snapCamera) {
	player_.Respawn(stage_.GetPlayerStart());
	if (snapCamera) {
		followCamera_.Snap(camera_, player_, stage_);
	} else {
		followCamera_.Reset(player_);
	}
	// 敵はカメラが映している範囲を見て出るので、カメラを合わせてから出し直す
	enemies_.Reset(stage_);
}

void MainScene::Finalize() {
	// ライトの実体はこのシーンと一緒に消えるので、既定から外しておく
	Model::SetDefaultDirectionalLight(nullptr);
	SetGameViewCursorVisible(false);
}

void MainScene::Update() {
#ifdef _DEBUG
	if (Input::GetInstance()->TriggerKey(DIK_F1)) {
		isEditing_ = !isEditing_;
		// 編集中はカーソルで指すので、ゲームの絵の上でもカーソルを消さない
		SetGameViewCursorVisible(isEditing_);
		if (!isEditing_) {
			// 編集を終えたら開始位置からやり直す。カメラは今の場所から補間で戻る
			RestartStage(false);
		}
	}
	if (isEditing_) {
		editor_.Update(camera_);
		return;
	}
#endif

	player_.Update(stage_);
	enemies_.Update(stage_, player_, camera_);

	// やられたら開始位置から。ミスの演出・残機ができたら置き換える
	if (player_.IsDefeated()) {
		RestartStage(true);
		return;
	}

	followCamera_.Update(camera_, player_, stage_);
}

void MainScene::Draw() {
	skybox_->Draw(camera_);

	stage_.Draw(camera_);
	enemies_.Draw(camera_);
	player_.Draw(camera_);
}

void MainScene::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Convoy");
	ImGui::TextUnformatted(isEditing_ ? "F1: back to game" : "F1: stage editor");
	ImGui::DragFloat3("Light dir", &directionalLight_->data->direction.x, 0.01f, -1.0f, 1.0f);
	ImGui::End();
	if (isEditing_) {
		editor_.DrawImGui(stage_, camera_);
	} else {
		player_.DrawImGui();
		followCamera_.DrawImGui();
		enemies_.DrawImGui();
	}
#endif
}
