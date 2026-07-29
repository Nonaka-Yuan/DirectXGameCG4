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
	Audio::GetInstance()->SoundUnload(&padBubbleSE_);
	Audio::GetInstance()->SoundUnload(&padDesideSE_);
	Audio::GetInstance()->SoundUnload(&padPiyoSE_);
	Audio::GetInstance()->SoundUnload(&padDoSE_);
}

void Player::Initialize(Model* playerModel, Camera* camera, const Vector3& position) {
	assert(playerModel);
	assert(camera);

	model_ = playerModel;
	camera_ = camera;
	textureHandle_ = TextureManager::GetInstance()->Load("resources/circle.png");
	uvCheckerHandle_ = TextureManager::GetInstance()->Load("resources/uvChecker.png");
	ringTextureHandle_ = TextureManager::GetInstance()->Load("resources/gradationLine.png");

	sphereModel_ = Model::CreateSphere(uvCheckerHandle_);
	sphereTransform_.Initialize();

	teapotModel_ = Model::CreateFromOBJ("teapot");
	teapotTransform_.rotation_.y = std::numbers::pi_v<float>;

	multiMeshModel_ = Model::CreateFromOBJ("multiMesh");
	multiMaterialModel_ = Model::CreateFromOBJ("multiMaterial");
	suzanneModel_ = Model::CreateFromOBJ("suzanne");
	bunnyModel_ = Model::CreateFromOBJ("bunny");

	slotTransform1_.Initialize();
	slotTransform1_.rotation_.y = std::numbers::pi_v<float>;
	slotTransform2_.Initialize();
	slotTransform2_.translation_.x = 2.0f;
	slotTransform2_.rotation_.y = std::numbers::pi_v<float>;

	sprite_ = Sprite::Create(uvCheckerHandle_, { 640.0f, 200.0f });
	sprite_->SetSize({ 320,180 });
	sprite_->SetPosition({ 640.0f, 200.0f });
	spriteTransform_.Initialize();
	spriteTransform_.translation_.x = 300.0f;
	spriteTransform_.translation_.y = 200.0f;

	worldTransform_.Initialize();
	worldTransform_.translation_ = position;
	worldTransform_.rotation_.y = std::numbers::pi_v<float>;

	color_.Initialize();
	color_.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });

	input_ = Input::GetInstance();

	padBubbleSE_ = Audio::GetInstance()->SoundLoadWave("resources/SE/Cartoon Bubbles Short.wav");
	padDesideSE_ = Audio::GetInstance()->SoundLoadWave("resources/SE/Game Entry Happy Short.wav");
	padPiyoSE_ = Audio::GetInstance()->SoundLoadWave("resources/SE/UIMisc_Kalimba 3 Up_CB Sounddesign_APPlicable Sounds.wav");
	padDoSE_ = Audio::GetInstance()->SoundLoadWave("resources/SE/Interface Accept Glassy Snap.wav");

	bodyPartsManager_.Initialize(&worldTransform_, kBodyPartsConfigPath_);
	keyframeAnimator_.Initialize(kAnimationConfigPath_);
	keyframeAnimator_.ApplyAnimationAtFrame(0, &bodyPartsManager_);
	bodyPartsManager_.Update(); // 初期行列を即時反映

	// ---- 通常パーティクルエフェクト ----
	/*particleEffect_ = Particle2D::Create(textureHandle_);
	particleEffect_->SetMaxInstanceCount(10);
	particleEffect_->SetColor({ 1.0f, 1.0f, 1.0f, 0.5f });
	particleEffect_->SetBlendMode(BlendMode::kAdd);*/

	// ---- GPU Particle 動作確認用 ----
	gpuParticleTest_ = GPUParticle::Create(textureHandle_);
	gpuParticleTest_->SetScaleRange({ 0.1f,0.1f,0.1f }, { 0.3f,0.3f,0.3f });
	gpuParticleTest_->SetVelocityRange({ -0.02f,-0.02f,-0.02f }, { 0.02f,0.02f,0.02f });
	gpuParticleTest_->SetLifeTimeRange(0.5f, 1.5f);
	gpuParticleTest_->SetColorRange({ 0.8f, 0.4f, 0.1f }, { 1.0f, 0.8f, 0.3f }); // オレンジ〜黄色系でばらつかせる
	gpuParticleTest_->SetEmitPosition({ 0.0f, 1.0f, 0.0f }); // 発生位置（球の中心）
	gpuParticleTest_->SetEmitRadius(0.3f);                   // 発生範囲の半径
	gpuParticleTest_->SetEmitCount(1);
	gpuParticleTest_->SetEmitFrequency(0.1f);

	//   emitter_.count = 4;
	//   emitter_.frequency = 0.05f;
	//   emitter_.minVelocity = { 0.0f, 0.0f, 0.0f };
	//   emitter_.maxVelocity = { 0.0f,  0.0f, 0.0f };
	//   emitter_.minScale = { 0.05f, 1.0f };
	//   emitter_.maxScale = { 0.05f, 1.0f };
	//   emitter_.minRotation = 0.0f;
	//   emitter_.maxRotation = std::numbers::pi_v<float> *2.0f;
	//   emitter_.minRotationSpeed = 0.0f;
	//   emitter_.maxRotationSpeed = 0.0f;
	//   emitter_.minLifeTime = 1.0f;
	//   emitter_.maxLifeTime = 1.0f;
	//   emitter_.minColor = { 0.0f, 0.0f, 0.0f, 0.5f };
	//   emitter_.maxColor = { 1.0f, 1.0f, 1.0f, 0.5f };
	//   emitter_.easingType = Particle2D::EasingType::Linear;

	//   accelerationField_.acceleration = { 15.0f, 0.0f, 0.0f };
	//   accelerationField_.area.min = { -1.0f, -1.0f, -1.0f };
	//   accelerationField_.area.max = { 1.0f,  1.0f,  1.0f };

	//   // ---- 風フィールド用パーティクルエフェクト ----
	//   // clothWindField_.direction の方向にパーティクルが流れる
	//   windParticleEffect_ = ClothUtility::CreateWindParticleEffect(textureHandle_, windEmitter_);

	//   // 速度・色はUpdate()でclothWindFieldと毎フレーム同期するため、ここでは初期値のみ設定
	//   windEmitter_.count = 3;
	//   windEmitter_.frequency = 0.05f;
	//   windEmitter_.minScale = { 0.5f, 0.5f };
	//   windEmitter_.maxScale = { 3.0f, 3.0f };
	//   windEmitter_.minRotation = 0.0f;
	//   windEmitter_.maxRotation = std::numbers::pi_v<float> *2.0f;
	//   windEmitter_.minRotationSpeed = -1.0f;
	//   windEmitter_.maxRotationSpeed = 1.0f;
	//   windEmitter_.minLifeTime = 0.5f;
	//   windEmitter_.maxLifeTime = 1.5f;
	//   // 淡い青白色：風の流れを視覚的に表現
	//   windEmitter_.minColor = { 0.6f, 0.85f, 1.0f, 0.1f };
	//   windEmitter_.maxColor = { 0.9f, 1.0f,  1.0f, 0.35f };
	//   windEmitter_.easingType = Particle2D::EasingType::EaseOut;

	//   Primitive::RingDesc ringDesc;
	//   ringDesc.innerRadius = 0.6f;
	//   ringDesc.outerRadius = 1.0f;
	//   ringDesc.segments = 32;
	//   ringDesc.mode = Primitive::RingMode::kBillboard2D; // 地面に出したいなら kFlat3D に変更

	//   ringEffect_ = Primitive::CreateRing(ringDesc, ringTextureHandle_);
	//   ringEffect_->SetBlendMode(BlendMode::kAdd);
	//   ringEffect_->SetPosition(GetWorldPosition());
	//   ringEffect_->Play(1.0f, /*startScale*/1.0f, /*endScale*/1.0f, /*startAlpha*/0.6f, /*endAlpha*/0.0f);

	//   Primitive::CylinderDesc cylinderDesc;
	//   cylinderDesc.radiusTop = 0.8f;
	//   cylinderDesc.radiusBottom = 0.8f;
	//   cylinderDesc.height = 3.0f;
	//   cylinderDesc.segments = 16;

	   //cylinderEffect_ = Primitive::CreateCylinder(cylinderDesc, ringTextureHandle_);
	//   cylinderEffect_->SetBlendMode(BlendMode::kAdd);
	//   cylinderEffect_->SetPosition(GetWorldPosition());
	//   cylinderEffect_->SetColor({ 0.4f, 0.8f, 1.0f, 1.0f }); // ObjectColor経由で反映される
	//   cylinderEffect_->SetRotation({ 0.0f, 0.0f, std::numbers::pi_v<float> });
	//   cylinderEffect_->SetUVScrollSpeed({ 1.0f, 0.0f });
	//   cylinderEffect_->Play(0.5f, /*startScale*/0.1f, /*endScale*/1.0f, /*startAlpha*/1.0f, /*endAlpha*/0.3f);

	   // ---- 布シミュレーション ----
	clothWorldTransform_.Initialize();
	clothWorldTransform_.translation_ = position;
	clothWorldTransform_.translation_.z += 1.5f;

	ClothUtility::LoadConfig("resources/cloth_config.json", clothSimData_, clothColliderData_, clothWorldTransform_, nullptr);
	clothModel_ = Model::CreateCloth(clothSimData_.size, static_cast<uint32_t>(clothSimData_.div));
	ClothUtility::LoadConfig("resources/cloth_config.json", clothSimData_, clothColliderData_, clothWorldTransform_, clothModel_.get());

	clothWorldTransform_.parent_ = &worldTransform_;
}

void Player::Update() {

	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();

	if (IsPadButtonTriggered(XINPUT_GAMEPAD_A)) {
		Audio::GetInstance()->SoundPlayWave(padBubbleSE_);
	}

	if (IsPadButtonTriggered(XINPUT_GAMEPAD_X)) {
		Audio::GetInstance()->SoundPlayWave(padDesideSE_);
	}

	if (IsPadButtonTriggered(XINPUT_GAMEPAD_Y)) {
		Audio::GetInstance()->SoundPlayWave(padPiyoSE_);
	}

	if (IsPadButtonTriggered(XINPUT_GAMEPAD_B)) {
		Audio::GetInstance()->SoundPlayWave(padDoSE_);
	}

	keyframeAnimator_.UpdatePlayback(&bodyPartsManager_);
	bodyPartsManager_.Update();

	/*if (bodyPartsManager_.GetBodyParts().empty() && model_) {
		model_->Update(worldTransform_, *camera_);
	}*/

	if (model_) {
		model_->Update(worldTransform_, *camera_);
	}

	slotTransform1_.UpdateMatrix();
	slotTransform1_.TransferMatrix();
	slotTransform2_.UpdateMatrix();
	slotTransform2_.TransferMatrix();

	if (sprite_) {
		spriteTransform_.UpdateMatrix();
		spriteTransform_.TransferMatrix();
		sprite_->Update(spriteTransform_);
	}

	if (clothModel_) {
		clothWorldTransform_.UpdateMatrix();
		clothWorldTransform_.TransferMatrix();

		Matrix4x4 matInverse = Inverse(clothWorldTransform_.matWorld_);

		for (auto& p : clothModel_->GetClothPoints()) {
			if (p.weight != 0.0f || p.anchorPartName.empty()) {
				continue;
			}
			Matrix4x4 partMat = GetPartWorldMatrix(p.anchorPartName);
			Vector3 worldPos = TransformVectorByMatrix(p.anchorLocalOffset, partMat);
			Vector3 simPos = TransformVectorByMatrix(worldPos, matInverse);
			p.pos = simPos;
			p.pre_pos = simPos;
		}

		auto matrixProvider = [this](const std::string& name) { return GetPartWorldMatrix(name); };
		auto collisionResolver = ClothUtility::CreateCollisionResolver(
			clothColliderData_, clothWorldTransform_.matWorld_, matInverse, matrixProvider);

		clothModel_->UpdateCloth(clothSimData_.dt, clothSimData_.gravity, &clothWindField_, collisionResolver);
	}

	// ---- 通常パーティクル更新 ----
	if (particleEffect_) {
		emitter_.position = GetWorldPosition();
		particleEffect_->UpdateEmitter(emitter_);
		particleEffect_->ApplyAccelerationField(accelerationField_);
		particleEffect_->Update();
	}

	// ---- GPU Particle 更新 ----
	if (gpuParticleTest_) {
		gpuParticleTest_->Update();
	}

	//if (ringEffect_) {
	//    ringEffect_->SetPosition(GetWorldPosition());

	//    // 再生が終わったらループさせてみる
	//    if (ringEffect_->IsFinished()) {
	//        ringEffect_->Play(1.0f, 1.0f, 1.0f, 0.6f, 0.0f);
	//    }

	//    ringEffect_->Update();
	//}

	//if (cylinderEffect_) {
	//	cylinderEffect_->SetPosition(GetWorldPosition());
	//	// 再生が終わったらループさせてみる
	//	if (cylinderEffect_->IsFinished()) {
	//		cylinderEffect_->Play(0.5f, 1.0f, 1.0f, 1.0f, 1.0f);
	//           cylinderEffect_->SetRotation({ 0.0f, 0.0f, std::numbers::pi_v<float>});
	//           cylinderEffect_->SetUVScrollSpeed({ 1.0f, 0.0f });
	//	}
	//	cylinderEffect_->Update();
	//}

	// ---- 風フィールドパーティクル更新 ----
	// clothWindField_ が有効なときだけ発生させ、風の方向・強さに応じて速度を決定する
	ClothUtility::UpdateWindParticle(clothWindField_, clothWorldTransform_.matWorld_, windEmitter_, windParticleEffect_.get());

#ifdef _DEBUG
	ImGui::Begin(" Debug");

	if (ImGui::TreeNode("Sprite Transform")) {
		ImGui::DragFloat3("Translate", &spriteTransform_.translation_.x, 0.1f);
		ImGui::DragFloat3("Rotate", &spriteTransform_.rotation_.x, 0.05f);
		ImGui::DragFloat3("Scale", &spriteTransform_.scale_.x, 0.1f);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Sprite UV Transform")) {
		MyMath::Vector2 uvTranslate = sprite_->GetUVTranslate();
		if (ImGui::DragFloat2("UV Translate", &uvTranslate.x, 0.01f)) {
			sprite_->SetUVTranslate(uvTranslate);
		}
		MyMath::Vector2 uvScale = sprite_->GetUVScale();
		if (ImGui::DragFloat2("UV Scale", &uvScale.x, 0.01f)) {
			sprite_->SetUVScale(uvScale);
		}
		float uvRotation = sprite_->GetUVRotation();
		if (ImGui::DragFloat("UV Rotation", &uvRotation, 0.01f)) {
			sprite_->SetUVRotation(uvRotation);
		}
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Model Slot 1")) {
		static const char* kModelNames[] = { "None", "Sphere", "Teapot", "MultiMesh", "MultiMaterial", "Suzanne","Bunny" };
		ImGui::Combo("Model", &slotModelIndex1_, kModelNames, IM_ARRAYSIZE(kModelNames));

		ImGui::DragFloat3("Translate", &slotTransform1_.translation_.x, 0.1f);
		ImGui::DragFloat3("Rotate", &slotTransform1_.rotation_.x, 0.05f);
		ImGui::DragFloat3("Scale", &slotTransform1_.scale_.x, 0.1f);

		DrawMaterialEditor("Material##Slot1", GetModelBySlotIndex(slotModelIndex1_));

		ImGui::TreePop();
	}

	// スロット2
	if (ImGui::TreeNode("Model Slot 2")) {
		static const char* kModelNames[] = { "None", "Sphere", "Teapot", "MultiMesh", "MultiMaterial", "Suzanne","Bunny" };
		ImGui::Combo("Model", &slotModelIndex2_, kModelNames, IM_ARRAYSIZE(kModelNames));

		ImGui::DragFloat3("Translate", &slotTransform2_.translation_.x, 0.1f);
		ImGui::DragFloat3("Rotate", &slotTransform2_.rotation_.x, 0.05f);
		ImGui::DragFloat3("Scale", &slotTransform2_.scale_.x, 0.1f);

		DrawMaterialEditor("Material##Slot2", GetModelBySlotIndex(slotModelIndex2_));

		ImGui::TreePop();
	}

	/*bodyPartsManager_.DrawEditor();
	keyframeAnimator_.DrawEditor(&bodyPartsManager_);

	if (ImGui::TreeNode("Acceleration Field")) {
		ImGui::DragFloat3("Acceleration", &accelerationField_.acceleration.x, 0.1f);
		ImGui::DragFloat3("Area Min", &accelerationField_.area.min.x, 0.1f);
		ImGui::DragFloat3("Area Max", &accelerationField_.area.max.x, 0.1f);
		ImGui::TreePop();
	}

	MyMath::Vector4 tempColor = color_.GetColor();
	if (ImGui::ColorEdit4("Color", &tempColor.x)) {
		color_.SetColor(tempColor);
		if (model_) {
			model_->SetColor(tempColor);
		}
		bodyPartsManager_.SetColor(tempColor);
		if (particleEffect_) {
			particleEffect_->SetColor(tempColor);
			emitter_.minColor.w = tempColor.w;
			emitter_.maxColor.w = tempColor.w;
		}
	}*/

	if (ImGui::Button("Save Cloth Config")) {
		ClothUtility::SaveConfig("resources/cloth_config.json", clothSimData_, clothColliderData_, clothWorldTransform_, clothModel_.get());
	}
	ClothUtility::DrawDebugUI(
		"Cloth Editor",
		clothModel_,
		clothWorldTransform_,
		clothSimData_,
		clothColliderData_,
		clothWindField_,
		windEmitter_,
		windParticleEffect_.get()
	);

	ImGui::End();
#endif
}

void Player::Draw(const Camera& camera) {
	/*bodyPartsManager_.Draw(camera);*/

	/*if (model_) {
		model_->Draw(worldTransform_, camera);
	}*/

	if (clothModel_) {
		if (clothSimData_.drawPolygon) {
			clothModel_->Draw(clothWorldTransform_, camera/*,uvCheckerHandle_*/);
		}
		clothModel_->DrawWireframe(clothWorldTransform_, clothSimData_.drawWireStruct, clothSimData_.drawWireShear, clothSimData_.drawWireBend);


		auto matrixProvider = [this](const std::string& name) { return GetPartWorldMatrix(name); };
		ClothUtility::DrawDebugPrimitives(clothModel_.get(), clothWorldTransform_, clothSimData_, clothColliderData_, matrixProvider);
	}


	if (Model* slotModel1 = GetModelBySlotIndex(slotModelIndex1_)) {
		slotModel1->Draw(slotTransform1_, camera);
	}
	if (Model* slotModel2 = GetModelBySlotIndex(slotModelIndex2_)) {
		slotModel2->Draw(slotTransform2_, camera);
	}

#ifdef _DEBUG

	/*if (model_) {
		model_->DrawSkeleton(worldTransform_);
	}*/

	//Particle2D::DrawDebugEmitter(emitter_);
	//Particle2D::DrawDebugAccelerationField(accelerationField_);

	//ClothUtility::DrawDebugWindField(clothWindField_, clothWorldTransform_.matWorld_, windEmitter_);
#endif
}

void Player::DrawParticle(const Camera& camera) {
	/* if (particleEffect_) {
		 particleEffect_->Draw(camera);
	 }*/

	 // GPU Particle 動作確認用の描画
	if (gpuParticleTest_) {
		gpuParticleTest_->Draw(camera);
	}

	if (sprite_) {
		sprite_->Draw(uvCheckerHandle_);
	}

	// リングエフェクトもパーティクルと同じタイミングで描画
	/*if (ringEffect_) {
		ringEffect_->Draw(camera);
	}

	if (cylinderEffect_) {
		cylinderEffect_->Draw(camera);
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

Model* Player::GetModelBySlotIndex(int index) const {
	switch (index) {
	case 0: return nullptr; // "None"
	case 1: return sphereModel_.get();
	case 2: return teapotModel_.get();
	case 3: return multiMeshModel_.get();
	case 4: return multiMaterialModel_.get();
	case 5: return suzanneModel_.get();
	case 6: return bunnyModel_.get();
	default: return nullptr;
	}
}

void Player::DrawMaterialEditor(const std::string& label, EwanEngine::Model* model) {
#ifdef _DEBUG
	if (!model) {
		return; // "None"選択時などはスキップ
	}

	if (ImGui::TreeNode(label.c_str())) {
		float shininess = model->GetShininess();
		if (ImGui::SliderFloat("Shininess", &shininess, 0.0f, 50.0f)) {
			model->SetShininess(shininess);
		}

		// ライティングモードの切り替え
		static const char* kLightingModeNames[] = { "None", "Lambert", "Half Lambert" };
		if (model->GetSubMeshCount() > 1) {
			// マルチメッシュ／マルチマテリアルモデル: サブメッシュごとに編集
			for (size_t i = 0; i < model->GetSubMeshCount(); ++i) {
				std::string subLabel = "SubMesh " + std::to_string(i);
				ImGui::PushID(static_cast<int>(i));

				int currentMode = static_cast<int>(model->GetSubMeshLightingMode(i));
				if (ImGui::Combo("Lighting Mode", &currentMode, kLightingModeNames, IM_ARRAYSIZE(kLightingModeNames))) {
					model->SetSubMeshLightingMode(i, static_cast<Model::LightingMode>(currentMode));
				}

				ImGui::PopID();
			}
		} else {

			int currentMode = static_cast<int>(model->GetLightingMode());
			if (ImGui::Combo("Lighting Mode", &currentMode, kLightingModeNames, IM_ARRAYSIZE(kLightingModeNames))) {
				model->SetLightingMode(static_cast<Model::LightingMode>(currentMode));
			}
		}

		if (model->GetSubMeshCount() > 1) {
			// マルチメッシュ／マルチマテリアルモデル: サブメッシュごとに編集
			for (size_t i = 0; i < model->GetSubMeshCount(); ++i) {
				ImGui::PushID(static_cast<int>(i + 1000)); // Lighting ModeループとのID衝突を避ける

				MyMath::Vector3 uvTranslate = model->GetSubMeshUVTranslate(i);
				if (ImGui::DragFloat3("UV Translate", &uvTranslate.x, 0.01f)) {
					model->SetSubMeshUVTranslate(i, uvTranslate);
				}
				MyMath::Vector3 uvScale = model->GetSubMeshUVScale(i);
				if (ImGui::DragFloat3("UV Scale", &uvScale.x, 0.01f)) {
					model->SetSubMeshUVScale(i, uvScale);
				}
				MyMath::Vector3 uvRotate = model->GetSubMeshUVRotate(i);
				if (ImGui::DragFloat3("UV Rotate", &uvRotate.x, 0.01f)) {
					model->SetSubMeshUVRotate(i, uvRotate);
				}

				ImGui::PopID();
			}
		} else {
			MyMath::Vector3 uvTranslate = model->GetUVTranslate();
			if (ImGui::DragFloat3("UV Translate", &uvTranslate.x, 0.01f)) {
				model->SetUVTranslate(uvTranslate);
			}
			MyMath::Vector3 uvScale = model->GetUVScale();
			if (ImGui::DragFloat3("UV Scale", &uvScale.x, 0.01f)) {
				model->SetUVScale(uvScale);
			}
			MyMath::Vector3 uvRotate = model->GetUVRotate();
			if (ImGui::DragFloat3("UV Rotate", &uvRotate.x, 0.01f)) {
				model->SetUVRotate(uvRotate);
			}
		}

		ImGui::TreePop();
	}
#endif
}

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