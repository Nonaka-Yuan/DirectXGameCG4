#include "ClothUtility.h"
#include "2D/Particle2D.h"
#include "3D/PrimitiveDrawer.h"
#include "3D/Model.h"
#include "3D/WorldTransform.h"
#include "Debug/ImGuiManager.h"
#include <algorithm>
#include <string>
#include "externals/nlohmann/json.hpp"
#include <fstream>
#include <numbers>

using namespace MyMath;

namespace EwanEngine {

    void ClothUtility::ResolveCollision(Vector3& worldPos, const ClothColliderData& colliders, const Matrix4x4& matWorld, const Matrix4x4& matInverse, const PartMatrixProvider& matrixProvider) {
        // --- 複数のスフィアとの衝突解決 ---
        for (const auto& c : colliders.spheres) {
            if (c.sphere.radius <= 0.0f) {
                continue;
            }

            Vector3 center;
            if (c.isLocal) {
                center = TransformVectorByMatrix(c.sphere.center, matWorld);
            } else {
                center = c.sphere.center;
            }

            Vector3 diff = worldPos - center;
            float dist = Length(diff);
            if (dist < c.sphere.radius) {
                worldPos = center + Normalize(diff) * c.sphere.radius;
            }
        }

        // --- 複数のAABBとの衝突解決 ---
        for (const auto& c : colliders.aabbs) {
            Vector3 checkPos;
            if (c.isLocal) {
                checkPos = TransformVectorByMatrix(worldPos, matInverse);
            } else {
                checkPos = worldPos;
            }

            if (checkPos.x > c.aabb.min.x && checkPos.x < c.aabb.max.x &&
                checkPos.y > c.aabb.min.y && checkPos.y < c.aabb.max.y &&
                checkPos.z > c.aabb.min.z && checkPos.z < c.aabb.max.z) {

                float dLeft = checkPos.x - c.aabb.min.x;
                float dRight = c.aabb.max.x - checkPos.x;
                float dBottom = checkPos.y - c.aabb.min.y;
                float dTop = c.aabb.max.y - checkPos.y;
                float dNear = checkPos.z - c.aabb.min.z;
                float dFar = c.aabb.max.z - checkPos.z;

                float minD = (std::min)({ dLeft, dRight, dBottom, dTop, dNear, dFar });
                if (minD == dLeft) {
                    checkPos.x = c.aabb.min.x;
                } else if (minD == dRight) {
                    checkPos.x = c.aabb.max.x;
                } else if (minD == dBottom) {
                    checkPos.y = c.aabb.min.y;
                } else if (minD == dTop) {
                    checkPos.y = c.aabb.max.y;
                } else if (minD == dNear) {
                    checkPos.z = c.aabb.min.z;
                } else if (minD == dFar) {
                    checkPos.z = c.aabb.max.z;
                }

                // 押し出し後、ローカル空間で計算していたらワールドに戻す
                if (c.isLocal) {
                    worldPos = TransformVectorByMatrix(checkPos, matWorld);
                } else {
                    worldPos = checkPos;
                }
            }
        }

        // --- 複数のOBBとの衝突解決 ---
        //for (const auto& c : colliders.obbs) {
        //    Matrix4x4 targetMatWorld = matWorld;
        //    Matrix4x4 targetMatInverse = matInverse;

        //    if (c.isLocal && !c.targetPartName.empty() && matrixProvider) {
        //        targetMatWorld = matrixProvider(c.targetPartName);
        //        targetMatInverse = Inverse(targetMatWorld); // そのパーツの逆行列
        //    }

        //    Vector3 checkPos;
        //    if (c.isLocal) {
        //        checkPos = TransformVectorByMatrix(worldPos, matInverse);
        //    } else {
        //        checkPos = worldPos;
        //    }

        //    // OBBの中心からの差分ベクトル
        //    Vector3 diff = checkPos - c.obb.center;

        //    // 各軸のローカル座標成分を取り出す
        //    float x = Dot(diff, c.obb.orientations[0]);
        //    float y = Dot(diff, c.obb.orientations[1]);
        //    float z = Dot(diff, c.obb.orientations[2]);

        //    // 点がOBBの中に入っているか判定
        //    if (std::abs(x) < c.obb.size.x &&
        //        std::abs(y) < c.obb.size.y &&
        //        std::abs(z) < c.obb.size.z) {

        //        // 面までの最短距離を計算
        //        float dx = c.obb.size.x - std::abs(x);
        //        float dy = c.obb.size.y - std::abs(y);
        //        float dz = c.obb.size.z - std::abs(z);

        //        float minD = (std::min)({ dx, dy, dz });

        //        // 一番近い面まで押し出す
        //        if (minD == dx) {
        //            if (x > 0.0f) { x = c.obb.size.x; } else { x = -c.obb.size.x; }
        //        } else if (minD == dy) {
        //            if (y > 0.0f) { y = c.obb.size.y; } else { y = -c.obb.size.y; }
        //        } else if (minD == dz) {
        //            if (z > 0.0f) { z = c.obb.size.z; } else { z = -c.obb.size.z; }
        //        }

        //        // OBBのローカル座標から空間座標に復元
        //        checkPos = c.obb.center + (c.obb.orientations[0] * x) + (c.obb.orientations[1] * y) + (c.obb.orientations[2] * z);

        //        if (c.isLocal) {
        //            // ▼ 戻す時もターゲットパーツの行列を使う
        //            worldPos = TransformVectorByMatrix(checkPos, targetMatWorld);
        //        } else {
        //            worldPos = checkPos;
        //        }
        //    }
        //}
    }

    //std::function<void(Vector3&)> ClothUtility::CreateCollisionResolver(
    //    const ClothColliderData& colliders,
    //    const Matrix4x4& matWorld,
    //    const Matrix4x4& matInverse,
    //    const PartMatrixProvider& matrixProvider) {
    //    return [=](Vector3& pos) {
    //        // 1. ローカル座標をワールド座標に変換
    //        Vector3 worldPos = TransformVectorByMatrix(pos, matWorld);

    //        // 2. 独立した判定関数にワールド座標と行列を渡して解決
    //        ResolveCollision(worldPos, colliders, matWorld, matInverse, matrixProvider);

    //        // 3. 逆変換してローカルに戻す
    //        pos = TransformVectorByMatrix(worldPos, matInverse);
    //    };
    //}

    std::function<void(MyMath::Vector3&)> ClothUtility::CreateCollisionResolver(
        const ClothColliderData& colliders,
        const MyMath::Matrix4x4& matWorld,
        const MyMath::Matrix4x4& matInverse,
        const PartMatrixProvider& matrixProvider) {

        // ＝＝＝ 事前計算フェーズ（毎フレーム1回だけ実行） ＝＝＝
        // 重い「文字列検索」と「行列計算」をここで済ませておく
        struct OBBWorldData {
            MyMath::Vector3 center;
            MyMath::Vector3 axes[3];
            MyMath::Vector3 size;
        };
        std::vector<OBBWorldData> obbWorldDataList;

        for (const auto& c : colliders.obbs) {
            OBBWorldData wd;
            wd.size = c.obb.size;

            MyMath::Matrix4x4 targetMat = matWorld;
            if (c.isLocal && !c.targetPartName.empty() && matrixProvider) {
                targetMat = matrixProvider(c.targetPartName);
            }

            if (c.isLocal) {
                wd.center = TransformVectorByMatrix(c.obb.center, targetMat);
                // 軸ベクトルをワールド空間に変換して正規化（逆行列を使わないアプローチ）
                wd.axes[0] = Normalize(TransformVectorByMatrix(c.obb.center + c.obb.orientations[0], targetMat) - wd.center);
                wd.axes[1] = Normalize(TransformVectorByMatrix(c.obb.center + c.obb.orientations[1], targetMat) - wd.center);
                wd.axes[2] = Normalize(TransformVectorByMatrix(c.obb.center + c.obb.orientations[2], targetMat) - wd.center);
            } else {
                wd.center = c.obb.center;
                wd.axes[0] = c.obb.orientations[0];
                wd.axes[1] = c.obb.orientations[1];
                wd.axes[2] = c.obb.orientations[2];
            }
            obbWorldDataList.push_back(wd);
        }

        // ＝＝＝ ラムダ式（全頂点×反復回数分、毎フレーム数千回呼ばれる） ＝＝＝
        return [=](MyMath::Vector3& pos) {
            // ローカル座標をワールド座標に変換
            MyMath::Vector3 worldPos = TransformVectorByMatrix(pos, matWorld);

            // ① Sphere と AABB は元の ResolveCollision に任せる
            ResolveCollision(worldPos, colliders, matWorld, matInverse, matrixProvider);

            // ② 事前計算した OBB の衝突解決（ワールド空間で直接計算）
            for (const auto& wd : obbWorldDataList) {
                MyMath::Vector3 diff = worldPos - wd.center;
                float x = Dot(diff, wd.axes[0]);
                float y = Dot(diff, wd.axes[1]);
                float z = Dot(diff, wd.axes[2]);

                // 点がOBBの中に入っているか判定
                if (std::abs(x) < wd.size.x && std::abs(y) < wd.size.y && std::abs(z) < wd.size.z) {
                    float dx = wd.size.x - std::abs(x);
                    float dy = wd.size.y - std::abs(y);
                    float dz = wd.size.z - std::abs(z);

                    float minD = (std::min)({ dx, dy, dz });

                    if (minD == dx) {
                        x = (x > 0.0f) ? wd.size.x : -wd.size.x;
                    } else if (minD == dy) {
                        y = (y > 0.0f) ? wd.size.y : -wd.size.y;
                    } else if (minD == dz) {
                        z = (z > 0.0f) ? wd.size.z : -wd.size.z;
                    }

                    // ワールド空間上で直接押し出し位置を計算して上書き
                    worldPos = wd.center + (wd.axes[0] * x) + (wd.axes[1] * y) + (wd.axes[2] * z);
                }
            }

            // ワールド座標をローカル座標に戻す
            pos = TransformVectorByMatrix(worldPos, matInverse);
            };
    }

    std::unique_ptr<Particle2D> ClothUtility::CreateWindParticleEffect(
        uint32_t textureHandle,
        Particle2D::Emitter& windEmitter,
        uint32_t maxInstanceCount) {

        auto windParticleEffect = Particle2D::Create(textureHandle);
        windParticleEffect->SetMaxInstanceCount(maxInstanceCount);
        windParticleEffect->SetBlendMode(BlendMode::kAdd);

        // 速度・色はUpdateWindParticle()で毎フレーム同期するため、ここでは初期値のみ設定
        windEmitter.count = 3;
        windEmitter.frequency = 0.05f;
        windEmitter.minScale = { 0.5f, 0.5f };
        windEmitter.maxScale = { 3.0f, 3.0f };
        windEmitter.minRotation = 0.0f;
        windEmitter.maxRotation = std::numbers::pi_v<float> *2.0f;
        windEmitter.minRotationSpeed = -1.0f;
        windEmitter.maxRotationSpeed = 1.0f;
        windEmitter.minLifeTime = 0.5f;
        windEmitter.maxLifeTime = 1.5f;
        // 淡い青白色：風の流れを視覚的に表現
        windEmitter.minColor = { 0.6f, 0.85f, 1.0f, 0.1f };
        windEmitter.maxColor = { 0.9f, 1.0f,  1.0f, 0.35f };
        windEmitter.easingType = Particle2D::EasingType::EaseOut;

        return windParticleEffect;
    }

    void ClothUtility::UpdateWindParticle(
        const ClothWindField& windField,
        const Matrix4x4& clothWorldMatrix,
        Particle2D::Emitter& windEmitter,
        Particle2D* windParticleEffect) {

        if (!windParticleEffect) {
            return;
        }

        if (windField.isActive) {
            // AABBとdirectionは布のローカル空間の値なので
            // clothWorldMatrix でワールド空間に変換してから使う
            const Vector3& aMin = windField.area.min;
            const Vector3& aMax = windField.area.max;

            const Vector3 localCenter = {
                (aMin.x + aMax.x) * 0.5f,
                (aMin.y + aMax.y) * 0.5f,
                (aMin.z + aMax.z) * 0.5f,
            };
            windEmitter.position = TransformVectorByMatrix(localCenter, clothWorldMatrix);

            const Vector3& dirLocal = windField.direction;
            const float dirLocalLen = std::sqrt(dirLocal.x * dirLocal.x + dirLocal.y * dirLocal.y + dirLocal.z * dirLocal.z);
            const Vector3 normDirLocal = (dirLocalLen > 1e-6f)
                ? Vector3{ dirLocal.x / dirLocalLen, dirLocal.y / dirLocalLen, dirLocal.z / dirLocalLen }
            : Vector3{ 0.0f, 0.0f, 1.0f };

            const Matrix4x4& wm = clothWorldMatrix;
            const Vector3 normDir = {
                normDirLocal.x * wm.m[0][0] + normDirLocal.y * wm.m[1][0] + normDirLocal.z * wm.m[2][0],
                normDirLocal.x * wm.m[0][1] + normDirLocal.y * wm.m[1][1] + normDirLocal.z * wm.m[2][1],
                normDirLocal.x * wm.m[0][2] + normDirLocal.y * wm.m[1][2] + normDirLocal.z * wm.m[2][2],
            };

            // 速度範囲：baseStrength ± gustiness で風速のゆらぎを表現
            const float minStr = (std::max)(0.0f, windField.baseStrength - windField.gustiness);
            const float maxStr = windField.baseStrength + windField.gustiness;
            const float spread = windField.gustiness * 0.25f;

            windEmitter.minVelocity = {
                normDir.x * minStr - spread,
                normDir.y * minStr - spread,
                normDir.z * minStr - spread,
            };
            windEmitter.maxVelocity = {
                normDir.x * maxStr + spread,
                normDir.y * maxStr + spread,
                normDir.z * maxStr + spread,
            };

            windEmitter.frequency = (std::max)(0.01f, 1.0f / (windField.frequency + 1.0f));

            windParticleEffect->UpdateEmitter(windEmitter);
        }

        // isActive = false のときも既存パーティクルを自然消滅させるため Update() は常に呼ぶ
        windParticleEffect->Update();
    }

    void ClothUtility::DrawDebugWindField(
        const ClothWindField& windField,
        const Matrix4x4& clothWorldMatrix,
        const Particle2D::Emitter& windEmitter) {
#ifdef _DEBUG
        if (!windField.isActive) {
            return;
        }

        auto* primitiveDrawer = PrimitiveDrawer::GetInstance();
        const Vector3& aMin = windField.area.min;
        const Vector3& aMax = windField.area.max;
        const Matrix4x4& wm = clothWorldMatrix;

        Vector3 v[8] = {
            {aMin.x, aMin.y, aMin.z}, {aMax.x, aMin.y, aMin.z},
            {aMin.x, aMax.y, aMin.z}, {aMax.x, aMax.y, aMin.z},
            {aMin.x, aMin.y, aMax.z}, {aMax.x, aMin.y, aMax.z},
            {aMin.x, aMax.y, aMax.z}, {aMax.x, aMax.y, aMax.z},
        };
        for (int i = 0; i < 8; ++i) {
            v[i] = TransformVectorByMatrix(v[i], wm);
        }
        const Vector4 aabbColor = { 0.3f, 0.75f, 1.0f, 1.0f };
        primitiveDrawer->DrawLine3d(v[0], v[1], aabbColor); primitiveDrawer->DrawLine3d(v[1], v[5], aabbColor);
        primitiveDrawer->DrawLine3d(v[5], v[4], aabbColor); primitiveDrawer->DrawLine3d(v[4], v[0], aabbColor);
        primitiveDrawer->DrawLine3d(v[2], v[3], aabbColor); primitiveDrawer->DrawLine3d(v[3], v[7], aabbColor);
        primitiveDrawer->DrawLine3d(v[7], v[6], aabbColor); primitiveDrawer->DrawLine3d(v[6], v[2], aabbColor);
        primitiveDrawer->DrawLine3d(v[0], v[2], aabbColor); primitiveDrawer->DrawLine3d(v[1], v[3], aabbColor);
        primitiveDrawer->DrawLine3d(v[4], v[6], aabbColor); primitiveDrawer->DrawLine3d(v[5], v[7], aabbColor);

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

        const Vector3& dirLocal = windField.direction;
        const float dLen = std::sqrt(dirLocal.x * dirLocal.x + dirLocal.y * dirLocal.y + dirLocal.z * dirLocal.z);
        if (dLen > 1e-6f) {
            const Vector3 nd = { dirLocal.x / dLen, dirLocal.y / dLen, dirLocal.z / dLen };
            const Vector3 worldDir = {
                nd.x * wm.m[0][0] + nd.y * wm.m[1][0] + nd.z * wm.m[2][0],
                nd.x * wm.m[0][1] + nd.y * wm.m[1][1] + nd.z * wm.m[2][1],
                nd.x * wm.m[0][2] + nd.y * wm.m[1][2] + nd.z * wm.m[2][2],
            };
            const float arrowLen = (std::max)(2.0f, windField.baseStrength * 0.1f);
            const Vector3 arrowEnd = {
                worldCenter.x + worldDir.x * arrowLen,
                worldCenter.y + worldDir.y * arrowLen,
                worldCenter.z + worldDir.z * arrowLen,
            };
            primitiveDrawer->DrawLine3d(worldCenter, arrowEnd, { 0.0f, 0.5f, 1.0f, 1.0f });
        }

        Particle2D::DrawDebugEmitter(windEmitter);
#endif
    }

    void ClothUtility::DrawDebugUI(
        const char* windowName,
        std::unique_ptr<Model>& clothModel,
        WorldTransform& transform,
        ClothSimulationData& simData,
        ClothColliderData& colliders,
        ClothWindField& windField,
        Particle2D::Emitter& windEmitter,
        Particle2D* windParticleEffect) {
#ifdef _DEBUG
        ImGui::Begin(windowName);

        if (ImGui::TreeNode("Cloth Simulation")) {
            ImGui::DragFloat("Delta Time", &simData.dt, 0.001f, 0.0f, 0.1f, "%.3f");
            ImGui::DragFloat3("Gravity", &simData.gravity.x, 0.1f);

            if (clothModel) {
                // ---- シミュレーション方式の切り替え ----
                {
                    auto& params = clothModel->GetClothParams();
                    int simTypeInt = static_cast<int>(params.simType);
                    const char* simTypeNames[] = { "Verlet (Mass-Spring)", "PBD (Position-Based)" };
                    if (ImGui::Combo("Sim Method", &simTypeInt, simTypeNames, IM_ARRAYSIZE(simTypeNames))) {
                        params.simType = static_cast<ClothSimType>(simTypeInt);
                        // 切り替え時は速度・予測位置をリセットして状態をクリーンにする
                        for (auto& p : clothModel->GetClothPoints()) {
                            p.velocity = {};
                            p.pre_pos = p.pos;
                        }
                    }
                }
                ImGui::Separator();

                if (ImGui::TreeNode("Spring Stiffness")) {
                    auto& params = clothModel->GetClothParams();

                    ImGui::SliderInt("Sub Steps", &params.subSteps, 1, 10);
                    ImGui::SliderInt("Relaxation Count", &params.relaxationCount, 1, 50);
                    ImGui::DragFloat("Damping", &params.damping, 0.001f, 0.800f, 1.000f, "%.3f");
                    ImGui::Separator();

                    ImGui::DragFloat("Base Strength", &params.stiffnessBase, 0.01f, 0.0f, 2.0f);
                    ImGui::Separator();
                    ImGui::Text("Structural");
                    ImGui::DragFloat("Stretch##Struct", &params.structuralStretch, 0.01f, 0.0f, 2.0f);
                    ImGui::DragFloat("Compress##Struct", &params.structuralCompress, 0.01f, 0.0f, 2.0f);
                    ImGui::Separator();
                    ImGui::Text("Shear");
                    ImGui::DragFloat("Stretch##Shear", &params.shearStretch, 0.01f, 0.0f, 2.0f);
                    ImGui::DragFloat("Compress##Shear", &params.shearCompress, 0.01f, 0.0f, 2.0f);
                    ImGui::Separator();
                    ImGui::Text("Bending");
                    ImGui::DragFloat("Stretch##Bend", &params.bendingStretch, 0.01f, 0.0f, 2.0f);
                    ImGui::DragFloat("Compress##Bend", &params.bendingCompress, 0.01f, 0.0f, 2.0f);
                    ImGui::Text("SimpleMode");
                    ImGui::DragFloat("Horizontal Blend", &params.horizontalBlend, 0.01f, 0.0f, 0.5f);
                    ImGui::TreePop();
                }

                if (ImGui::TreeNode("Manipulate Cloth Points")) {
                    uint32_t maxDiv = clothModel->GetClothDiv();
                    auto& points = clothModel->GetClothPoints();

                    ImGui::SliderInt("Target X", &simData.selectedX, 0, static_cast<int>(maxDiv));
                    ImGui::SliderInt("Target Y", &simData.selectedY, 0, static_cast<int>(maxDiv));

                    int index = simData.selectedY * (maxDiv + 1) + simData.selectedX;
                    if (index >= 0 && index < static_cast<int>(points.size())) {
                        ClothPoint& p = points[index];
                        ImGui::Separator();
                        ImGui::Text("Single Point: [%d, %d]", simData.selectedX, simData.selectedY);

                        bool isFixed = (p.weight == 0.0f);
                        if (ImGui::Checkbox("Fix this point (Weight = 0)", &isFixed)) {
                            if (isFixed) {
                                p.weight = 0.0f;
                            } else {
                                p.weight = 1.0f;
                            }
                        }

                        if (isFixed) {
                            ImGui::Indent();

                            // パーツ名入力用のバッファ
                            char nameBuffer[128];
                            snprintf(nameBuffer, sizeof(nameBuffer), "%s", p.anchorPartName.c_str());
                            if (ImGui::InputText("Anchor Part Name", nameBuffer, sizeof(nameBuffer))) {
                                p.anchorPartName = nameBuffer;
                            }

                            // パーツのローカル空間における配置オフセット
                            ImGui::DragFloat3("Anchor Local Offset", &p.anchorLocalOffset.x, 0.05f);

                            ImGui::Unindent();
                            ImGui::Separator();
                        }

                        if (ImGui::DragFloat3("Point Position", &p.pos.x, 0.05f)) {
                            p.pre_pos = p.pos;
                        }
                    }

                    // --- ウェイトの一列一括オンオフ機能 ---
                    ImGui::Separator();
                    ImGui::Text("Batch Manipulation (Row / Column)");

                    // Y行（横一列）のウェイトを一括で固定（0.0f）または解除（1.0f）
                    if (ImGui::Button("Fix Row (Y)")) {
                        for (uint32_t x = 0; x <= maxDiv; ++x) {
                            // 選択中のY行に対して、すべてのX列のインデックスを計算
                            int idx = simData.selectedY * (maxDiv + 1) + x;
                            if (idx >= 0 && idx < static_cast<int>(points.size())) {
                                points[idx].weight = 0.0f;
                            }
                        }
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Unfix Row (Y)")) {
                        for (uint32_t x = 0; x <= maxDiv; ++x) {
                            int idx = simData.selectedY * (maxDiv + 1) + x;
                            if (idx >= 0 && idx < static_cast<int>(points.size())) {
                                points[idx].weight = 1.0f;
                            }
                        }
                    }

                    // X列（縦一列）のウェイトを一括で固定（0.0f）または解除（1.0f）
                    if (ImGui::Button("Fix Col (X)")) {
                        for (uint32_t y = 0; y <= maxDiv; ++y) {
                            // 選択中のX列に対して、すべてのY行のインデックスを計算
                            int idx = y * (maxDiv + 1) + simData.selectedX;
                            if (idx >= 0 && idx < static_cast<int>(points.size())) {
                                points[idx].weight = 0.0f;
                            }
                        }
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Unfix Col (X)")) {
                        for (uint32_t y = 0; y <= maxDiv; ++y) {
                            int idx = y * (maxDiv + 1) + simData.selectedX;
                            if (idx >= 0 && idx < static_cast<int>(points.size())) {
                                points[idx].weight = 1.0f;
                            }
                        }
                    }

                    ImGui::TreePop();
                }

                if (ImGui::TreeNode("Cloth Rendering Mode")) {
                    ImGui::Checkbox("Draw Polygon ", &simData.drawPolygon);
                    ImGui::Separator();
                    ImGui::Checkbox("Structural", &simData.drawWireStruct);
                    ImGui::Checkbox("Shear", &simData.drawWireShear);
                    ImGui::Checkbox("Bending", &simData.drawWireBend);
                    ImGui::TreePop();
                }
            }

            if (ImGui::TreeNode("Cloth Colliders (Multiple)")) {

                // Sphereの管理
                if (ImGui::Button("Add Sphere Collider")) {
                    colliders.spheres.push_back({ {{0.0f, -1.0f, 0.0f}, 1.2f}, true });
                }
                for (size_t i = 0; i < colliders.spheres.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i) + 100);
                    std::string label = "Sphere " + std::to_string(i);
                    if (ImGui::TreeNode(label.c_str())) {
                        ImGui::Checkbox("Is Local (Follow Cloth)", &colliders.spheres[i].isLocal);
                        ImGui::DragFloat3("Center", &colliders.spheres[i].sphere.center.x, 0.1f);
                        ImGui::DragFloat("Radius", &colliders.spheres[i].sphere.radius, 0.05f, 0.0f, 10.0f);
                        if (ImGui::Button("Delete")) {
                            colliders.spheres.erase(colliders.spheres.begin() + i);
                            ImGui::TreePop();
                            ImGui::PopID();
                            break;
                        }
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }

                ImGui::Separator();

                // AABBの管理
                if (ImGui::Button("Add AABB Collider")) {
                    colliders.aabbs.push_back({ {{-1.0f, -2.0f, -1.0f}, {1.0f, 0.0f, 1.0f}}, false });
                }
                for (size_t i = 0; i < colliders.aabbs.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i) + 200);
                    std::string label = "AABB " + std::to_string(i);
                    if (ImGui::TreeNode(label.c_str())) {
                        ImGui::Checkbox("Is Local (Follow Cloth)", &colliders.aabbs[i].isLocal);
                        ImGui::DragFloat3("Min", &colliders.aabbs[i].aabb.min.x, 0.1f);
                        ImGui::DragFloat3("Max", &colliders.aabbs[i].aabb.max.x, 0.1f);
                        if (ImGui::Button("Delete")) {
                            colliders.aabbs.erase(colliders.aabbs.begin() + i);
                            ImGui::TreePop();
                            ImGui::PopID();
                            break;
                        }
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }

                ImGui::Separator();

                // --- OBBの管理 ---
                if (ImGui::Button("Add OBB Collider")) {
                    ClothOBBCollider newOBB;
                    newOBB.obb.center = { 0.0f, -2.0f, 0.0f };
                    newOBB.obb.size = { 1.0f, 1.0f, 1.0f };
                    newOBB.rotation = { 0.0f, 0.0f, 0.0f };
                    newOBB.isLocal = false;
                    colliders.obbs.push_back(newOBB);
                }
                for (size_t i = 0; i < colliders.obbs.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i) + 300);
                    std::string label = "OBB " + std::to_string(i);
                    if (ImGui::TreeNode(label.c_str())) {
                        ImGui::Checkbox("Is Local (Follow Cloth)", &colliders.obbs[i].isLocal);

                        // パーツ名を入力するテキストボックス
                        char partNameBuf[64] = "";
                        // 現在の文字列をバッファにコピー
                        strncpy_s(partNameBuf, sizeof(partNameBuf), colliders.obbs[i].targetPartName.c_str(), _TRUNCATE);
                        // ImGuiで入力
                        if (ImGui::InputText("Target Part", partNameBuf, sizeof(partNameBuf))) {
                            // 変更があれば文字列に戻す
                            colliders.obbs[i].targetPartName = partNameBuf;
                        }

                        ImGui::DragFloat3("Center", &colliders.obbs[i].obb.center.x, 0.1f);
                        ImGui::DragFloat3("Size (Half-Extents)", &colliders.obbs[i].obb.size.x, 0.1f);

                        // OBBの回転をいじった場合、基底ベクトル（orientations）を再計算する
                        if (ImGui::DragFloat3("Rotation", &colliders.obbs[i].rotation.x, 0.05f)) {
                            float sx = std::sin(colliders.obbs[i].rotation.x);
                            float cx = std::cos(colliders.obbs[i].rotation.x);
                            float sy = std::sin(colliders.obbs[i].rotation.y);
                            float cy = std::cos(colliders.obbs[i].rotation.y);
                            float sz = std::sin(colliders.obbs[i].rotation.z);
                            float cz = std::cos(colliders.obbs[i].rotation.z);

                            colliders.obbs[i].obb.orientations[0] = { cy * cz, cy * sz, -sy };
                            colliders.obbs[i].obb.orientations[1] = { sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy };
                            colliders.obbs[i].obb.orientations[2] = { cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy };
                        }

                        if (ImGui::Button("Delete")) {
                            colliders.obbs.erase(colliders.obbs.begin() + i);
                            ImGui::TreePop();
                            ImGui::PopID();
                            break;
                        }
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }

                ImGui::TreePop();
            }

            if (ImGui::TreeNode("Cloth Transform")) {
                ImGui::DragFloat3("Position", &transform.translation_.x, 0.1f);
                ImGui::DragFloat3("Rotation", &transform.rotation_.x, 0.05f);
                ImGui::DragFloat3("Scale", &transform.scale_.x, 0.1f);
                ImGui::TreePop();
            }

            if (ImGui::TreeNode("Cloth Wind Field")) {
                ImGui::Checkbox("Is Active", &windField.isActive);
                ImGui::DragFloat3("Direction", &windField.direction.x, 0.05f);
                ImGui::DragFloat("Base Strength", &windField.baseStrength, 0.1f);
                ImGui::DragFloat("Gustiness (Noise)", &windField.gustiness, 0.1f);
                ImGui::DragFloat("Frequency", &windField.frequency, 0.1f);
                ImGui::Separator();
                ImGui::DragFloat3("Area Min", &windField.area.min.x, 0.1f);
                ImGui::DragFloat3("Area Max", &windField.area.max.x, 0.1f);
                ImGui::TreePop();
            }

            // 風パーティクルのデバッグUI
            if (windParticleEffect && ImGui::TreeNode("Wind Particle Effect")) {
                ImGui::ColorEdit4("Min Color", &windEmitter.minColor.x);
                ImGui::ColorEdit4("Max Color", &windEmitter.maxColor.x);
                ImGui::DragInt("Emit Count", reinterpret_cast<int*>(&windEmitter.count), 1, 1, 20);
                ImGui::DragFloat2("Min Scale", &windEmitter.minScale.x, 0.1f, 0.0f, 20.0f);
                ImGui::DragFloat2("Max Scale", &windEmitter.maxScale.x, 0.1f, 0.0f, 20.0f);
                ImGui::DragFloat("Min LifeTime", &windEmitter.minLifeTime, 0.05f, 0.1f, 5.0f);
                ImGui::DragFloat("Max LifeTime", &windEmitter.maxLifeTime, 0.05f, 0.1f, 5.0f);
                ImGui::TreePop();
            }
            ImGui::Separator();
            ImGui::Text("Regenerate Grid Settings");
            ImGui::DragFloat2("Size", &simData.size.x, 0.1f, 0.5f, 20.0f);
            ImGui::SliderInt("Division", &simData.div, 2, 64);
            if (ImGui::Button("Recreate Cloth")) {
                clothModel = Model::CreateCloth(simData.size, static_cast<uint32_t>(simData.div));
            }
            ImGui::TreePop();
        }
        ImGui::End();
#endif
    }

    void ClothUtility::DrawDebugPrimitives(
        const Model* clothModel,
        const WorldTransform& transform,
        const ClothSimulationData& simData,
        const ClothColliderData& colliders,
        const PartMatrixProvider& matrixProvider
    ) {
        if (!clothModel) return;

        auto primitiveDrawer = PrimitiveDrawer::GetInstance();

        // 選択マーカーの描画
        if (simData.drawPolygon) {
            uint32_t maxDiv = clothModel->GetClothDiv();
            auto points = const_cast<Model*>(clothModel)->GetClothPoints();
            int index = simData.selectedY * (maxDiv + 1) + simData.selectedX;

            if (index >= 0 && index < static_cast<int>(points.size())) {
                Vector3 localPos = points[index].pos;
                Vector3 worldPos = TransformVectorByMatrix(localPos, transform.matWorld_);

                float markerSize = 0.2f;
                Vector4 markerColor = { 1.0f, 0.0f, 0.0f, 1.0f };

                primitiveDrawer->DrawLine3d({ worldPos.x - markerSize, worldPos.y, worldPos.z }, { worldPos.x + markerSize, worldPos.y, worldPos.z }, markerColor);
                primitiveDrawer->DrawLine3d({ worldPos.x, worldPos.y - markerSize, worldPos.z }, { worldPos.x, worldPos.y + markerSize, worldPos.z }, markerColor);
                primitiveDrawer->DrawLine3d({ worldPos.x, worldPos.y, worldPos.z - markerSize }, { worldPos.x, worldPos.y, worldPos.z + markerSize }, markerColor);
            }
        }

        // コライダーの描画 (AABB, Sphere)
        Vector4 colliderColor = { 0.0f, 1.0f, 0.0f, 1.0f }; // 緑色

        // スフィア描画
        for (const auto& c : colliders.spheres) {
            Vector3 center;
            if (c.isLocal) {
                center = TransformVectorByMatrix(c.sphere.center, transform.matWorld_);
            } else {
                center = c.sphere.center;
            }
            primitiveDrawer->DrawSphere(center, c.sphere.radius, colliderColor);
        }

        // AABB描画
        for (const auto& c : colliders.aabbs) {
            if (c.isLocal) {
                // ローカルAABBの場合、布が回転しているとワールド上ではOBBになるため、8頂点を計算して描画
                Vector3 v[8] = {
                    {c.aabb.min.x, c.aabb.min.y, c.aabb.min.z}, {c.aabb.max.x, c.aabb.min.y, c.aabb.min.z},
                    {c.aabb.min.x, c.aabb.max.y, c.aabb.min.z}, {c.aabb.max.x, c.aabb.max.y, c.aabb.min.z},
                    {c.aabb.min.x, c.aabb.min.y, c.aabb.max.z}, {c.aabb.max.x, c.aabb.min.y, c.aabb.max.z},
                    {c.aabb.min.x, c.aabb.max.y, c.aabb.max.z}, {c.aabb.max.x, c.aabb.max.y, c.aabb.max.z}
                };
                for (int i = 0; i < 8; ++i) {
                    v[i] = TransformVectorByMatrix(v[i], transform.matWorld_);
                }

                primitiveDrawer->DrawLine3d(v[0], v[1], colliderColor); primitiveDrawer->DrawLine3d(v[1], v[5], colliderColor);
                primitiveDrawer->DrawLine3d(v[5], v[4], colliderColor); primitiveDrawer->DrawLine3d(v[4], v[0], colliderColor);
                primitiveDrawer->DrawLine3d(v[2], v[3], colliderColor); primitiveDrawer->DrawLine3d(v[3], v[7], colliderColor);
                primitiveDrawer->DrawLine3d(v[7], v[6], colliderColor); primitiveDrawer->DrawLine3d(v[6], v[2], colliderColor);
                primitiveDrawer->DrawLine3d(v[0], v[2], colliderColor); primitiveDrawer->DrawLine3d(v[1], v[3], colliderColor);
                primitiveDrawer->DrawLine3d(v[4], v[6], colliderColor); primitiveDrawer->DrawLine3d(v[5], v[7], colliderColor);
            } else {
                // ワールド空間ならそのまま描画
                primitiveDrawer->DrawAABB(c.aabb, colliderColor);
            }
        }

        for (const auto& c : colliders.obbs) {
            Vector3 v[8];

            Matrix4x4 targetMatWorld = transform.matWorld_;
            if (c.isLocal && !c.targetPartName.empty() && matrixProvider) {
                targetMatWorld = matrixProvider(c.targetPartName);
            }

            for (int i = 0; i < 8; ++i) {
                float sx; if (i & 1) { sx = c.obb.size.x; } else { sx = -c.obb.size.x; }
                float sy; if (i & 2) { sy = c.obb.size.y; } else { sy = -c.obb.size.y; }
                float sz; if (i & 4) { sz = c.obb.size.z; } else { sz = -c.obb.size.z; }

                // OBBのローカル座標から中心・姿勢を加味して空間座標を作る
                Vector3 localPos = c.obb.center + (c.obb.orientations[0] * sx) + (c.obb.orientations[1] * sy) + (c.obb.orientations[2] * sz);

                if (c.isLocal) {
                    // ▼ transform.matWorld_ ではなく targetMatWorld で変換する
                    v[i] = TransformVectorByMatrix(localPos, targetMatWorld);
                } else {
                    v[i] = localPos;
                }
            }

            // 12本の線分を描画
            primitiveDrawer->DrawLine3d(v[0], v[1], colliderColor); primitiveDrawer->DrawLine3d(v[1], v[3], colliderColor);
            primitiveDrawer->DrawLine3d(v[3], v[2], colliderColor); primitiveDrawer->DrawLine3d(v[2], v[0], colliderColor);
            primitiveDrawer->DrawLine3d(v[4], v[5], colliderColor); primitiveDrawer->DrawLine3d(v[5], v[7], colliderColor);
            primitiveDrawer->DrawLine3d(v[7], v[6], colliderColor); primitiveDrawer->DrawLine3d(v[6], v[4], colliderColor);
            primitiveDrawer->DrawLine3d(v[0], v[4], colliderColor); primitiveDrawer->DrawLine3d(v[1], v[5], colliderColor);
            primitiveDrawer->DrawLine3d(v[2], v[6], colliderColor); primitiveDrawer->DrawLine3d(v[3], v[7], colliderColor);
        }
    }

    using json = nlohmann::json;

    // --- 内部ヘルパー関数 (Vector型の変換) ---
    static json Vector3ToJson(const MyMath::Vector3& v) {
        return json{ {"x", v.x}, {"y", v.y}, {"z", v.z} };
    }
    static MyMath::Vector3 JsonToVector3(const json& j) {
        return MyMath::Vector3{ j.at("x").get<float>(), j.at("y").get<float>(), j.at("z").get<float>() };
    }

    static json Vector2ToJson(const MyMath::Vector2& v) {
        return json{ {"x", v.x}, {"y", v.y} };
    }
    static MyMath::Vector2 JsonToVector2(const json& j) {
        return MyMath::Vector2{ j.at("x").get<float>(), j.at("y").get<float>() };
    }

    // --- 保存処理 ---
    void ClothUtility::SaveConfig(const std::string& filePath, const ClothSimulationData& simData, const ClothColliderData& colliderData, const WorldTransform& transform, Model* clothModel) {
        json root;

        // トランスフォームの保存
        root["transform"]["translation"] = Vector3ToJson(transform.translation_);
        root["transform"]["rotation"] = Vector3ToJson(transform.rotation_);
        root["transform"]["scale"] = Vector3ToJson(transform.scale_);

        // SimulationData の保存
        root["simData"]["gravity"] = Vector3ToJson(simData.gravity);
        root["simData"]["size"] = Vector2ToJson(simData.size);
        root["simData"]["div"] = simData.div;
        root["simData"]["drawPolygon"] = simData.drawPolygon;
        root["simData"]["drawWireStruct"] = simData.drawWireStruct;
        root["simData"]["drawWireShear"] = simData.drawWireShear;
        root["simData"]["drawWireBend"] = simData.drawWireBend;

        // ColliderData (Spheres) の保存
        root["colliders"]["spheres"] = json::array();
        for (const auto& c : colliderData.spheres) {
            json sJson;
            sJson["center"] = Vector3ToJson(c.sphere.center);
            sJson["radius"] = c.sphere.radius;
            sJson["isLocal"] = c.isLocal;
            root["colliders"]["spheres"].push_back(sJson);
        }

        // ColliderData (OBBs) の保存 
        root["colliders"]["obbs"] = json::array();
        for (const auto& c : colliderData.obbs) {
            json oJson;
            oJson["center"] = Vector3ToJson(c.obb.center);
            oJson["size"] = Vector3ToJson(c.obb.size);
            oJson["rotation"] = Vector3ToJson(c.rotation);
            oJson["isLocal"] = c.isLocal;

            // パーツ名の保存
            oJson["targetPartName"] = c.targetPartName;

            root["colliders"]["obbs"].push_back(oJson);
        }

        // ColliderData (AABBs) の保存
        root["colliders"]["aabbs"] = json::array();
        for (const auto& c : colliderData.aabbs) {
            json aJson;
            aJson["min"] = Vector3ToJson(c.aabb.min);
            aJson["max"] = Vector3ToJson(c.aabb.max);
            aJson["isLocal"] = c.isLocal;
            root["colliders"]["aabbs"].push_back(aJson);
        }

        if (clothModel) {
            root["points"] = json::array();
            for (const auto& p : clothModel->GetClothPoints()) {
                json pJson;
                pJson["pos"] = Vector3ToJson(p.pos);
                pJson["weight"] = p.weight;

                pJson["anchorPartName"] = p.anchorPartName;
                pJson["anchorLocalOffset"] = Vector3ToJson(p.anchorLocalOffset);

                root["points"].push_back(pJson);
            }
        }

        // ファイル書き込み
        std::ofstream file(filePath);
        if (file.is_open()) {
            file << root.dump(4); // インデント4で整形して出力
        }
    }

    // --- 読み込み処理 ---
    bool ClothUtility::LoadConfig(const std::string& filePath, ClothSimulationData& simData, ClothColliderData& colliderData, WorldTransform& transform, Model* clothModel) {
        std::ifstream file(filePath);
        if (!file.is_open()) {
            return false; // ファイルが存在しない場合は初期状態のままにする
        }

        try {
            json root;
            file >> root;

            // トランスフォームの読み込み
            if (root.contains("transform")) {
                const auto& t = root["transform"];
                if (t.contains("translation")) transform.translation_ = JsonToVector3(t["translation"]);
                if (t.contains("rotation")) transform.rotation_ = JsonToVector3(t["rotation"]);
                if (t.contains("scale")) transform.scale_ = JsonToVector3(t["scale"]);
            }

            // SimulationData の読み込み
            if (root.contains("simData")) {
                const auto& s = root["simData"];
                if (s.contains("gravity")) simData.gravity = JsonToVector3(s["gravity"]);
                if (s.contains("size")) simData.size = JsonToVector2(s["size"]);
                if (s.contains("div")) simData.div = s["div"].get<int>();
                if (s.contains("drawPolygon")) simData.drawPolygon = s["drawPolygon"].get<bool>();
                if (s.contains("drawWireStruct")) simData.drawWireStruct = s["drawWireStruct"].get<bool>();
                if (s.contains("drawWireShear")) simData.drawWireShear = s["drawWireShear"].get<bool>();
                if (s.contains("drawWireBend")) simData.drawWireBend = s["drawWireBend"].get<bool>();
            }

            // ColliderData の読み込み
            if (root.contains("colliders")) {
                const auto& cData = root["colliders"];

                // スフィア
                if (cData.contains("spheres")) {
                    colliderData.spheres.clear();
                    for (const auto& sJson : cData["spheres"]) {
                        ClothSphereCollider c;
                        c.sphere.center = JsonToVector3(sJson["center"]);
                        c.sphere.radius = sJson["radius"].get<float>();
                        c.isLocal = sJson["isLocal"].get<bool>();
                        colliderData.spheres.push_back(c);
                    }
                }

                // AABB
                if (cData.contains("aabbs")) {
                    colliderData.aabbs.clear();
                    for (const auto& aJson : cData["aabbs"]) {
                        ClothAABBCollider c;
                        c.aabb.min = JsonToVector3(aJson["min"]);
                        c.aabb.max = JsonToVector3(aJson["max"]);
                        c.isLocal = aJson["isLocal"].get<bool>();
                        colliderData.aabbs.push_back(c);
                    }
                }

                // OBB
                if (cData.contains("obbs")) {
                    colliderData.obbs.clear();
                    for (const auto& oJson : cData["obbs"]) {
                        ClothOBBCollider c;
                        c.obb.center = JsonToVector3(oJson["center"]);
                        c.obb.size = JsonToVector3(oJson["size"]);
                        c.rotation = JsonToVector3(oJson["rotation"]);
                        c.isLocal = oJson["isLocal"].get<bool>();

                        if (oJson.contains("targetPartName")) {
                            c.targetPartName = oJson["targetPartName"].get<std::string>();
                        }
                        // 回転角(rotation)からマトリックスを生成する処理を別途通してください
                        colliderData.obbs.push_back(c);
                    }
                }
            }

            if (clothModel && root.contains("points")) {
                auto& points = clothModel->GetClothPoints();
                const auto& pointsJson = root["points"];

                // 安全のため、モデルの頂点数とJSONの保存頂点数が一致している場合のみ適用する
                if (points.size() == pointsJson.size()) {
                    for (size_t i = 0; i < points.size(); ++i) {
                        points[i].pos = JsonToVector3(pointsJson[i]["pos"]);
                        points[i].pre_pos = points[i].pos;
                        points[i].weight = pointsJson[i]["weight"].get<float>();

                        if (pointsJson[i].contains("anchorPartName")) {
                            points[i].anchorPartName = pointsJson[i]["anchorPartName"].get<std::string>();
                        } else {
                            points[i].anchorPartName = "";
                        }

                        if (pointsJson[i].contains("anchorLocalOffset")) {
                            points[i].anchorLocalOffset = JsonToVector3(pointsJson[i]["anchorLocalOffset"]);
                        } else {
                            points[i].anchorLocalOffset = { 0.0f, 0.0f, 0.0f };
                        }
                    }
                }
            }
            return true;
        } catch (...) {
            return false; // パースエラーなどの対策
        }
    }

}