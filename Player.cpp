#include "Player.h"
#include <cassert>
#include <numbers>
#include <cmath>
#include <algorithm>
#include <Xinput.h>

using namespace EwanEngine;
using namespace MyMath;

Player::Player() {}
Player::~Player() {
}

void Player::Initialize(Model* playerModel, Camera* camera, const Vector3& position) {
	assert(playerModel);
	assert(camera);

	model_ = playerModel;
	camera_ = camera;


	worldTransform_.Initialize();
	worldTransform_.translation_ = position;
	worldTransform_.rotation_.y = std::numbers::pi_v<float>;

	color_.Initialize();
	color_.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });

	input_ = Input::GetInstance();

	bodyPartsManager_.Initialize(&worldTransform_, kBodyPartsConfigPath_);
	keyframeAnimator_.Initialize(kAnimationConfigPath_);
	keyframeAnimator_.ApplyAnimationAtFrame(0, &bodyPartsManager_);
	bodyPartsManager_.Update(); // 初期行列を即時反映

	// ---- GPU Particle 動作確認用 ----
	//gpuParticleTest_ = GPUParticle::Create(textureHandle_);
	//gpuParticleTest_->SetScaleRange({ 0.1f,0.1f,0.1f }, { 0.3f,0.3f,0.3f });
	//gpuParticleTest_->SetVelocityRange({ -0.02f,-0.02f,-0.02f }, { 0.02f,0.02f,0.02f });
	//gpuParticleTest_->SetLifeTimeRange(0.5f, 1.5f);
	//gpuParticleTest_->SetColorRange({ 0.8f, 0.4f, 0.1f }, { 1.0f, 0.8f, 0.3f }); // オレンジ〜黄色系でばらつかせる
	//gpuParticleTest_->SetEmitPosition({ 0.0f, 1.0f, 0.0f }); // 発生位置（球の中心）
	//gpuParticleTest_->SetEmitRadius(0.3f);                   // 発生範囲の半径
	//gpuParticleTest_->SetEmitCount(1);
	//gpuParticleTest_->SetEmitFrequency(0.1f);
}

void Player::Update() {

	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();


	if (model_) {
		model_->Update(worldTransform_, *camera_);
	}


	

	// ---- GPU Particle 更新 ----
	/*if (gpuParticleTest_) {
		gpuParticleTest_->Update();
	}*/


#ifdef _DEBUG

#endif
}

void Player::Draw(const Camera& camera) {
	/*bodyPartsManager_.Draw(camera);*/

	if (model_) {
		model_->Draw(worldTransform_, camera);
	}

	


#ifdef _DEBUG

	if (model_) {
		model_->DrawSkeleton(worldTransform_);
	}

	//Particle2D::DrawDebugEmitter(emitter_);
	//Particle2D::DrawDebugAccelerationField(accelerationField_);

	//ClothUtility::DrawDebugWindField(clothWindField_, clothWorldTransform_.matWorld_, windEmitter_);
#endif
}

void Player::DrawParticle(const Camera& camera) {

	 // GPU Particle 動作確認用の描画
	/*if (gpuParticleTest_) {
		gpuParticleTest_->Draw(camera);
	}*/
}

Vector3 Player::GetWorldPosition() {
	return {
		worldTransform_.matWorld_.m[3][0],
		worldTransform_.matWorld_.m[3][1],
		worldTransform_.matWorld_.m[3][2]
	};
}

Vector2 Player::ProjectToScreen(const Vector3& worldPosition) const {
	Vector3 projected = Project(
		worldPosition,
		0.0f, 0.0f, WinApp::kWindowWidth, WinApp::kWindowHeight,
		camera_->matView, camera_->matProjection
	);
	return { projected.x, projected.y };
}

Matrix4x4 Player::GetPartWorldMatrix(const std::string& partName) const {
	return bodyPartsManager_.GetPartWorldMatrix(partName);
}



//void Player::DrawMaterialEditor(const std::string& label, EwanEngine::Model* model) {
//#ifdef _DEBUG
//	if (!model) {
//		return; // "None"選択時などはスキップ
//	}
//
//	if (ImGui::TreeNode(label.c_str())) {
//		float shininess = model->GetShininess();
//		if (ImGui::SliderFloat("Shininess", &shininess, 0.0f, 50.0f)) {
//			model->SetShininess(shininess);
//		}
//
//		// ライティングモードの切り替え
//		static const char* kLightingModeNames[] = { "None", "Lambert", "Half Lambert" };
//		if (model->GetSubMeshCount() > 1) {
//			// マルチメッシュ／マルチマテリアルモデル: サブメッシュごとに編集
//			for (size_t i = 0; i < model->GetSubMeshCount(); ++i) {
//				std::string subLabel = "SubMesh " + std::to_string(i);
//				ImGui::PushID(static_cast<int>(i));
//
//				int currentMode = static_cast<int>(model->GetSubMeshLightingMode(i));
//				if (ImGui::Combo("Lighting Mode", &currentMode, kLightingModeNames, IM_ARRAYSIZE(kLightingModeNames))) {
//					model->SetSubMeshLightingMode(i, static_cast<Model::LightingMode>(currentMode));
//				}
//
//				ImGui::PopID();
//			}
//		} else {
//
//			int currentMode = static_cast<int>(model->GetLightingMode());
//			if (ImGui::Combo("Lighting Mode", &currentMode, kLightingModeNames, IM_ARRAYSIZE(kLightingModeNames))) {
//				model->SetLightingMode(static_cast<Model::LightingMode>(currentMode));
//			}
//		}
//
//		if (model->GetSubMeshCount() > 1) {
//			// マルチメッシュ／マルチマテリアルモデル: サブメッシュごとに編集
//			for (size_t i = 0; i < model->GetSubMeshCount(); ++i) {
//				ImGui::PushID(static_cast<int>(i + 1000)); // Lighting ModeループとのID衝突を避ける
//
//				MyMath::Vector3 uvTranslate = model->GetSubMeshUVTranslate(i);
//				if (ImGui::DragFloat3("UV Translate", &uvTranslate.x, 0.01f)) {
//					model->SetSubMeshUVTranslate(i, uvTranslate);
//				}
//				MyMath::Vector3 uvScale = model->GetSubMeshUVScale(i);
//				if (ImGui::DragFloat3("UV Scale", &uvScale.x, 0.01f)) {
//					model->SetSubMeshUVScale(i, uvScale);
//				}
//				MyMath::Vector3 uvRotate = model->GetSubMeshUVRotate(i);
//				if (ImGui::DragFloat3("UV Rotate", &uvRotate.x, 0.01f)) {
//					model->SetSubMeshUVRotate(i, uvRotate);
//				}
//
//				ImGui::PopID();
//			}
//		} else {
//			MyMath::Vector3 uvTranslate = model->GetUVTranslate();
//			if (ImGui::DragFloat3("UV Translate", &uvTranslate.x, 0.01f)) {
//				model->SetUVTranslate(uvTranslate);
//			}
//			MyMath::Vector3 uvScale = model->GetUVScale();
//			if (ImGui::DragFloat3("UV Scale", &uvScale.x, 0.01f)) {
//				model->SetUVScale(uvScale);
//			}
//			MyMath::Vector3 uvRotate = model->GetUVRotate();
//			if (ImGui::DragFloat3("UV Rotate", &uvRotate.x, 0.01f)) {
//				model->SetUVRotate(uvRotate);
//			}
//		}
//
//		ImGui::TreePop();
//	}
//#endif
//}

bool Player::IsPadButtonTriggered(WORD button, int32_t padIndex) const {
	XINPUT_STATE current{};
	XINPUT_STATE previous{};

	if (!input_->GetJoystickState(padIndex, current)) {
		return false; // 指定インデックスのパッドが接続されていない
	}
	if (!input_->GetJoystickStatePrevious(padIndex, previous)) {
		return false;
	}

	bool isPressed = (current.Gamepad.wButtons & button) != 0;
	bool wasPressed = (previous.Gamepad.wButtons & button) != 0;
	return isPressed && !wasPressed;
}