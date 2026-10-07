#include "MainScene.h"

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;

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

	player_.Initialize();

}

void MainScene::Finalize() {
	// ライトの実体はこのシーンと一緒に消えるので、既定から外しておく
	Model::SetDefaultDirectionalLight(nullptr);
}

void MainScene::Update() {
	player_.Update();
}

void MainScene::Draw() {
	skybox_->Draw(camera_);

	player_.Draw(camera_);
}

void MainScene::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Convoy");
	ImGui::DragFloat3("Light dir", &directionalLight_->data->direction.x, 0.01f, -1.0f, 1.0f);
	ImGui::End();
	player_.DrawImGui();
#endif
}
