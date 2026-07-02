#include "Player.h"
#include <cassert>
#include <numbers>
#include <cmath>
#include <algorithm>
#include <Xinput.h>

using namespace EwanEngine;
using namespace MyMath;

Player::Player() {}
Player::~Player() {}

void Player::Initialize(Model* playerModel, Camera* camera, const Vector3& position) {
    assert(playerModel);
    assert(camera);

    model_ = playerModel;
    camera_ = camera;
    textureHandle_ = TextureManager::GetInstance()->Load("resources/circle.png");
    uvCheckerHandle_ = TextureManager::GetInstance()->Load("resources/uvChecker.png");
	ringTextureHandle_ = TextureManager::GetInstance()->Load("resources/gradationLine.png");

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

    // ---- 通常パーティクルエフェクト ----
    particleEffect_ = Particle2D::Create(textureHandle_);
    particleEffect_->SetMaxInstanceCount(10);
    particleEffect_->SetColor({ 1.0f, 1.0f, 1.0f, 0.5f });
    particleEffect_->SetBlendMode(BlendMode::kAdd);

    emitter_.count = 4;
    emitter_.frequency = 0.05f;
    emitter_.minVelocity = { 0.0f, 0.0f, 0.0f };
    emitter_.maxVelocity = { 0.0f,  0.0f, 0.0f };
    emitter_.minScale = { 0.05f, 1.0f };
    emitter_.maxScale = { 0.05f, 1.0f };
    emitter_.minRotation = 0.0f;
    emitter_.maxRotation = std::numbers::pi_v<float> *2.0f;
    emitter_.minRotationSpeed = 0.0f;
    emitter_.maxRotationSpeed = 0.0f;
    emitter_.minLifeTime = 1.0f;
    emitter_.maxLifeTime = 1.0f;
    emitter_.minColor = { 0.0f, 0.0f, 0.0f, 0.5f };
    emitter_.maxColor = { 1.0f, 1.0f, 1.0f, 0.5f };
    emitter_.easingType = Particle2D::EasingType::Linear;

    accelerationField_.acceleration = { 15.0f, 0.0f, 0.0f };
    accelerationField_.area.min = { -1.0f, -1.0f, -1.0f };
    accelerationField_.area.max = { 1.0f,  1.0f,  1.0f };

    // ---- 風フィールド用パーティクルエフェクト ----
    // clothWindField_.direction の方向にパーティクルが流れる
    windParticleEffect_ = Particle2D::Create(textureHandle_);
    windParticleEffect_->SetMaxInstanceCount(200);
    windParticleEffect_->SetBlendMode(BlendMode::kAdd);

    // 速度・色はUpdate()でclothWindFieldと毎フレーム同期するため、ここでは初期値のみ設定
    windEmitter_.count = 3;
    windEmitter_.frequency = 0.05f;
    windEmitter_.minScale = { 0.5f, 0.5f };
    windEmitter_.maxScale = { 3.0f, 3.0f };
    windEmitter_.minRotation = 0.0f;
    windEmitter_.maxRotation = std::numbers::pi_v<float> *2.0f;
    windEmitter_.minRotationSpeed = -1.0f;
    windEmitter_.maxRotationSpeed = 1.0f;
    windEmitter_.minLifeTime = 0.5f;
    windEmitter_.maxLifeTime = 1.5f;
    // 淡い青白色：風の流れを視覚的に表現
    windEmitter_.minColor = { 0.6f, 0.85f, 1.0f, 0.1f };
    windEmitter_.maxColor = { 0.9f, 1.0f,  1.0f, 0.35f };
    windEmitter_.easingType = Particle2D::EasingType::EaseOut;

    Primitive::RingDesc ringDesc;
    ringDesc.innerRadius = 0.6f;
    ringDesc.outerRadius = 1.0f;
    ringDesc.segments = 32;
    ringDesc.mode = Primitive::RingMode::kBillboard2D; // 地面に出したいなら kFlat3D に変更

    ringEffect_ = Primitive::CreateRing(ringDesc, ringTextureHandle_);
    ringEffect_->SetBlendMode(BlendMode::kAdd);
    ringEffect_->SetPosition(GetWorldPosition());
    ringEffect_->Play(1.0f, /*startScale*/1.0f, /*endScale*/1.0f, /*startAlpha*/0.6f, /*endAlpha*/0.0f);

    Primitive::CylinderDesc cylinderDesc;
    cylinderDesc.radiusTop = 0.8f;
    cylinderDesc.radiusBottom = 0.8f;
    cylinderDesc.height = 3.0f;
    cylinderDesc.segments = 16;
    cylinderDesc.hasCaps = false; // 上下貫通の光の柱っぽくしたいならfalseのままでOK

	cylinderEffect_ = Primitive::CreateCylinder(cylinderDesc, ringTextureHandle_);
    cylinderEffect_->SetBlendMode(BlendMode::kAdd);
    cylinderEffect_->SetPosition(GetWorldPosition());
    cylinderEffect_->SetColor({ 0.4f, 0.8f, 1.0f, 1.0f }); // ObjectColor経由で反映される
    cylinderEffect_->SetRotation({ 0.0f, 0.0f, std::numbers::pi_v<float> *0.5f });
    cylinderEffect_->Play(0.5f, /*startScale*/0.1f, /*endScale*/1.0f, /*startAlpha*/1.0f, /*endAlpha*/0.3f);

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
    keyframeAnimator_.UpdatePlayback(&bodyPartsManager_);

    worldTransform_.UpdateMatrix();
    worldTransform_.TransferMatrix();
    bodyPartsManager_.Update();

    if (bodyPartsManager_.GetBodyParts().empty() && model_) {
        model_->Update(worldTransform_, *camera_);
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

    if (ringEffect_) {
        ringEffect_->SetPosition(GetWorldPosition());

        // 再生が終わったらループさせてみる（不要なら if ブロックごと削除）
        if (ringEffect_->IsFinished()) {
            ringEffect_->Play(1.0f, 1.0f, 1.0f, 0.6f, 0.0f);
        }

        ringEffect_->Update();
    }

	if (cylinderEffect_) {
		cylinderEffect_->SetPosition(GetWorldPosition());
		// 再生が終わったらループさせてみる（不要なら if ブロックごと削除）
		if (cylinderEffect_->IsFinished()) {
			cylinderEffect_->Play(0.5f, 1.0f, 1.0f, 1.0f, 1.0f);
            cylinderEffect_->SetRotation({ 0.0f, 0.0f, std::numbers::pi_v<float>});
		}
		cylinderEffect_->Update();
	}

    // ---- 風フィールドパーティクル更新 ----
    // clothWindField_ が有効なときだけ発生させ、風の方向・強さに応じて速度を決定する
    if (windParticleEffect_) {
        if (clothWindField_.isActive) {
            // AABBとdirectionは布のローカル空間の値なので
            // clothWorldTransform_.matWorld_ でワールド空間に変換してから使う
            const Vector3& aMin = clothWindField_.area.min;
            const Vector3& aMax = clothWindField_.area.max;

            // AABB中心（ローカル）をワールド空間へ変換してエミッター位置とする
            const Vector3 localCenter = {
                (aMin.x + aMax.x) * 0.5f,
                (aMin.y + aMax.y) * 0.5f,
                (aMin.z + aMax.z) * 0.5f,
            };
            windEmitter_.position = TransformVectorByMatrix(localCenter, clothWorldTransform_.matWorld_);

            // direction（ローカル）を回転のみでワールド空間へ変換（平行移動成分は使わない）
            const Vector3& dirLocal = clothWindField_.direction;
            const float dirLocalLen = std::sqrt(dirLocal.x * dirLocal.x + dirLocal.y * dirLocal.y + dirLocal.z * dirLocal.z);
            const Vector3 normDirLocal = (dirLocalLen > 1e-6f)
                ? Vector3{ dirLocal.x / dirLocalLen, dirLocal.y / dirLocalLen, dirLocal.z / dirLocalLen }
            : Vector3{ 0.0f, 0.0f, 1.0f };

            // 行列の上3×3（回転・スケール部）のみで方向ベクトルを変換
            const Matrix4x4& wm = clothWorldTransform_.matWorld_;
            const Vector3 normDir = {
                normDirLocal.x * wm.m[0][0] + normDirLocal.y * wm.m[1][0] + normDirLocal.z * wm.m[2][0],
                normDirLocal.x * wm.m[0][1] + normDirLocal.y * wm.m[1][1] + normDirLocal.z * wm.m[2][1],
                normDirLocal.x * wm.m[0][2] + normDirLocal.y * wm.m[1][2] + normDirLocal.z * wm.m[2][2],
            };

            // 速度範囲：baseStrength ± gustiness で風速のゆらぎを表現
            // さらに gustiness * 0.25 をXYZ各軸に加算し横広がりを付与
            const float minStr = (std::max)(0.0f, clothWindField_.baseStrength - clothWindField_.gustiness);
            const float maxStr = clothWindField_.baseStrength + clothWindField_.gustiness;
            const float spread = clothWindField_.gustiness * 0.25f;

            windEmitter_.minVelocity = {
                normDir.x * minStr - spread,
                normDir.y * minStr - spread,
                normDir.z * minStr - spread,
            };
            windEmitter_.maxVelocity = {
                normDir.x * maxStr + spread,
                normDir.y * maxStr + spread,
                normDir.z * maxStr + spread,
            };

            // frequency も clothWindField_.frequency に追従させる
            windEmitter_.frequency = (std::max)(0.01f, 1.0f / (clothWindField_.frequency + 1.0f));

            windParticleEffect_->UpdateEmitter(windEmitter_);
        }

        // isActive = false のときも既存パーティクルを自然消滅させるため Update() は常に呼ぶ
        windParticleEffect_->Update();
    }

#ifdef _DEBUG
    ImGui::Begin("Player Debug");

    if (ImGui::TreeNode("Player Transform")) {
        ImGui::DragFloat3("Position", &worldTransform_.translation_.x, 0.1f);
        ImGui::DragFloat3("Rotation", &worldTransform_.rotation_.x, 0.05f);
        ImGui::DragFloat3("Scale", &worldTransform_.scale_.x, 0.1f);
        ImGui::TreePop();
    }

    bodyPartsManager_.DrawEditor();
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
    }

    if (ImGui::TreeNode("Cloth Wind Field")) {
        ImGui::Checkbox("Is Active", &clothWindField_.isActive);
        ImGui::DragFloat3("Direction", &clothWindField_.direction.x, 0.05f);
        ImGui::DragFloat("Base Strength", &clothWindField_.baseStrength, 0.1f);
        ImGui::DragFloat("Gustiness (Noise)", &clothWindField_.gustiness, 0.1f);
        ImGui::DragFloat("Frequency", &clothWindField_.frequency, 0.1f);
        ImGui::Separator();
        ImGui::DragFloat3("Area Min", &clothWindField_.area.min.x, 0.1f);
        ImGui::DragFloat3("Area Max", &clothWindField_.area.max.x, 0.1f);
        ImGui::TreePop();
    }

    // 風パーティクルのデバッグUI
    if (windParticleEffect_ && ImGui::TreeNode("Wind Particle Effect")) {
        ImGui::ColorEdit4("Min Color", &windEmitter_.minColor.x);
        ImGui::ColorEdit4("Max Color", &windEmitter_.maxColor.x);
        ImGui::DragInt("Emit Count", reinterpret_cast<int*>(&windEmitter_.count), 1, 1, 20);
        ImGui::DragFloat2("Min Scale", &windEmitter_.minScale.x, 0.1f, 0.0f, 20.0f);
        ImGui::DragFloat2("Max Scale", &windEmitter_.maxScale.x, 0.1f, 0.0f, 20.0f);
        ImGui::DragFloat("Min LifeTime", &windEmitter_.minLifeTime, 0.05f, 0.1f, 5.0f);
        ImGui::DragFloat("Max LifeTime", &windEmitter_.maxLifeTime, 0.05f, 0.1f, 5.0f);
        ImGui::TreePop();
    }

    if (ImGui::Button("Save Cloth Config")) {
        ClothUtility::SaveConfig("resources/cloth_config.json", clothSimData_, clothColliderData_, clothWorldTransform_, clothModel_.get());
    }
    ClothUtility::DrawDebugUI("Cloth Editor", clothModel_, clothWorldTransform_, clothSimData_, clothColliderData_);

    ImGui::End();
#endif
}

void Player::Draw(const Camera& camera) {
   /* if (bodyPartsManager_.GetBodyParts().empty()) {
        if (model_) {
            model_->Draw(worldTransform_, camera);
        }
    } else {
        bodyPartsManager_.Draw(camera);
    }*/

    //if (clothModel_) {
    //    if (clothSimData_.drawPolygon) {
    //        clothModel_->Draw(clothWorldTransform_, camera/*,uvCheckerHandle_*/);
    //    }
    //    clothModel_->DrawWireframe(clothWorldTransform_, clothSimData_.drawWireStruct, clothSimData_.drawWireShear, clothSimData_.drawWireBend);

    //    auto matrixProvider = [this](const std::string& name) { return GetPartWorldMatrix(name); };
    //    ClothUtility::DrawDebugPrimitives(clothModel_.get(), clothWorldTransform_, clothSimData_, clothColliderData_, matrixProvider);
    //}

#ifdef _DEBUG
    Particle2D::DrawDebugEmitter(emitter_);
    Particle2D::DrawDebugAccelerationField(accelerationField_);

    // 風フィールドのデバッグ描画
    if (clothWindField_.isActive) {
        auto* primitiveDrawer = PrimitiveDrawer::GetInstance();
        const Vector3& aMin = clothWindField_.area.min;
        const Vector3& aMax = clothWindField_.area.max;
        const Matrix4x4& wm = clothWorldTransform_.matWorld_;

        // AABBの8頂点をローカル→ワールドに変換して12辺をワイヤーフレーム描画
        Vector3 v[8] = {
            {aMin.x, aMin.y, aMin.z}, {aMax.x, aMin.y, aMin.z},
            {aMin.x, aMax.y, aMin.z}, {aMax.x, aMax.y, aMin.z},
            {aMin.x, aMin.y, aMax.z}, {aMax.x, aMin.y, aMax.z},
            {aMin.x, aMax.y, aMax.z}, {aMax.x, aMax.y, aMax.z},
        };
        for (int i = 0; i < 8; ++i) {
            v[i] = TransformVectorByMatrix(v[i], wm);
        }
        const Vector4 aabbColor = { 0.3f, 0.75f, 1.0f, 1.0f }; // 水色
        primitiveDrawer->DrawLine3d(v[0], v[1], aabbColor); primitiveDrawer->DrawLine3d(v[1], v[5], aabbColor);
        primitiveDrawer->DrawLine3d(v[5], v[4], aabbColor); primitiveDrawer->DrawLine3d(v[4], v[0], aabbColor);
        primitiveDrawer->DrawLine3d(v[2], v[3], aabbColor); primitiveDrawer->DrawLine3d(v[3], v[7], aabbColor);
        primitiveDrawer->DrawLine3d(v[7], v[6], aabbColor); primitiveDrawer->DrawLine3d(v[6], v[2], aabbColor);
        primitiveDrawer->DrawLine3d(v[0], v[2], aabbColor); primitiveDrawer->DrawLine3d(v[1], v[3], aabbColor);
        primitiveDrawer->DrawLine3d(v[4], v[6], aabbColor); primitiveDrawer->DrawLine3d(v[5], v[7], aabbColor);

        // AABB中心（ローカル→ワールド）を黄色の十字マーカーで表示
        const Vector3 localCenter = {
            (aMin.x + aMax.x) * 0.5f,
            (aMin.y + aMax.y) * 0.5f,
            (aMin.z + aMax.z) * 0.5f,
        };
        const Vector3 worldCenter = TransformVectorByMatrix(localCenter, wm);
        const float markerSize = 0.4f;
        const Vector4 centerColor = { 1.0f, 0.85f, 0.0f, 1.0f };
        primitiveDrawer->DrawLine3d({ worldCenter.x - markerSize, worldCenter.y, worldCenter.z }, { worldCenter.x + markerSize, worldCenter.y, worldCenter.z }, centerColor);
        primitiveDrawer->DrawLine3d({ worldCenter.x, worldCenter.y - markerSize, worldCenter.z }, { worldCenter.x, worldCenter.y + markerSize, worldCenter.z }, centerColor);
        primitiveDrawer->DrawLine3d({ worldCenter.x, worldCenter.y, worldCenter.z - markerSize }, { worldCenter.x, worldCenter.y, worldCenter.z + markerSize }, centerColor);

        // direction（ローカル）を回転のみでワールド変換し、中心から矢印を描画
        const Vector3& dirLocal = clothWindField_.direction;
        const float dLen = std::sqrt(dirLocal.x * dirLocal.x + dirLocal.y * dirLocal.y + dirLocal.z * dirLocal.z);
        if (dLen > 1e-6f) {
            const Vector3 nd = { dirLocal.x / dLen, dirLocal.y / dLen, dirLocal.z / dLen };
            const Vector3 worldDir = {
                nd.x * wm.m[0][0] + nd.y * wm.m[1][0] + nd.z * wm.m[2][0],
                nd.x * wm.m[0][1] + nd.y * wm.m[1][1] + nd.z * wm.m[2][1],
                nd.x * wm.m[0][2] + nd.y * wm.m[1][2] + nd.z * wm.m[2][2],
            };
            const float arrowLen = (std::max)(2.0f, clothWindField_.baseStrength * 0.1f);
            const Vector3 arrowEnd = {
                worldCenter.x + worldDir.x * arrowLen,
                worldCenter.y + worldDir.y * arrowLen,
                worldCenter.z + worldDir.z * arrowLen,
            };
            primitiveDrawer->DrawLine3d(worldCenter, arrowEnd, { 0.0f, 0.5f, 1.0f, 1.0f }); // 青
        }

        Particle2D::DrawDebugEmitter(windEmitter_);
    }
#endif
}

void Player::DrawParticle(const Camera& camera) {
    if (particleEffect_) {
        particleEffect_->Draw(camera);
    }

    // 風パーティクルは isActive に関わらず描画（既存パーティクルを自然消滅させるため）
    if (windParticleEffect_) {
        windParticleEffect_->Draw(camera);
    }

    // リングエフェクトもパーティクルと同じタイミングで描画
    if (ringEffect_) {
        ringEffect_->Draw(camera);
    }

	if (cylinderEffect_) {
		cylinderEffect_->Draw(camera);
	}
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
        0.0f, 0.0f, 1280.0f, 720.0f,
        camera_->matView, camera_->matProjection
    );
    return { projected.x, projected.y };
}

Matrix4x4 Player::GetPartWorldMatrix(const std::string& partName) const {
    return bodyPartsManager_.GetPartWorldMatrix(partName);
}