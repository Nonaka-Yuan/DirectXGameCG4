#include "KeyframeAnimator.h"

#include <fstream>

#include "externals/nlohmann/json.hpp"

#include "BodyPartsManager.h"
#include "Base/FrameTimer.h"
#include "3D/WorldTransform.h"
#include "Debug/ImGuiManager.h"
#include "Math/JsonConverter.h"

using namespace MyMath;

namespace EwanEngine {

    //=============================================================================
    // 内部の道具
    //=============================================================================


    // ===== Vector3 の要素ごとの線形補間 =====
    Vector3 LerpVector3(const Vector3& a, const Vector3& b, float t) {
        return {
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t
        };
    }

    //=============================================================================
    // 初期化
    //=============================================================================


    // ===== 作る =====
    KeyframeAnimator::KeyframeAnimator() {}

    // ===== 初期化 =====
    void KeyframeAnimator::Initialize(const std::string& configPath) {
        configPath_ = configPath;
        LoadConfig();
    }

    //=============================================================================
    // 保存・読み込み
    //=============================================================================


    // ===== JSON から読む =====
    // JSONからアニメーション設定と全トラックデータを読み込み
    void KeyframeAnimator::LoadConfig() {
        animations_.clear();

        std::ifstream file(configPath_);
        if (!file.is_open()) return;

        try {
            nlohmann::json root;
            file >> root;

            // --- タイムラインのメタデータ読み込み ---
            animationStartFrame_ = root.value("startFrame", animationStartFrame_);
            animationEndFrame_ = root.value("endFrame", animationEndFrame_);
            if (animationEndFrame_ <= animationStartFrame_) {
                animationEndFrame_ = animationStartFrame_ + 1; // 矛盾がある場合は最低1フレーム確保
            }
            animationFps_ = (std::max)(1, root.value("fps", animationFps_));
            animationCurrentFrame_ = std::clamp(root.value("currentFrame", animationStartFrame_), animationStartFrame_, animationEndFrame_);
            isAnimationLooping_ = root.value("loop", isAnimationLooping_);

            if (!root.contains("tracks") || !root.at("tracks").is_array()) return;

            // --- 各パーツごとのトラックとキーフレームの解析 ---
            for (const nlohmann::json& trackJson : root.at("tracks")) {
                PartAnimation animation;
                animation.partName = trackJson.value("part", "");
                if (animation.partName.empty() || !trackJson.contains("keyframes") || !trackJson.at("keyframes").is_array()) {
                    continue;
                }

                for (const nlohmann::json& keyJson : trackJson.at("keyframes")) {
                    AnimationKeyframe keyframe;
                    keyframe.frame = keyJson.value("frame", 0);
                    keyframe.translation = ReadVector3(keyJson, "translation", { 0.0f, 0.0f, 0.0f });
                    keyframe.rotation = ReadVector3(keyJson, "rotation", { 0.0f, 0.0f, 0.0f });
                    keyframe.scale = ReadVector3(keyJson, "scale", { 1.0f, 1.0f, 1.0f });
                    animation.keyframes.push_back(keyframe);
                }

                // 読み込み後にフレーム順でソートを保証
                SortAnimationKeyframes(animation);
                animations_.push_back(animation);
            }
        } catch (...) {
            // パース失敗時はデータをリセット
            animations_.clear();
        }
    }

    // ===== JSON に書く =====
    // 現在のアニメーションデータをJSONに書き出し保存
    void KeyframeAnimator::SaveConfig() const {
        nlohmann::json root;
        root["startFrame"] = animationStartFrame_;
        root["endFrame"] = animationEndFrame_;
        root["currentFrame"] = animationCurrentFrame_;
        root["fps"] = animationFps_;
        root["loop"] = isAnimationLooping_;
        root["tracks"] = nlohmann::json::array();

        for (const PartAnimation& animation : animations_) {
            nlohmann::json trackJson;
            trackJson["part"] = animation.partName;
            trackJson["keyframes"] = nlohmann::json::array();

            for (const AnimationKeyframe& keyframe : animation.keyframes) {
                nlohmann::json keyJson;
                keyJson["frame"] = keyframe.frame;
                keyJson["translation"] = WriteVector3(keyframe.translation);
                keyJson["rotation"] = WriteVector3(keyframe.rotation);
                keyJson["scale"] = WriteVector3(keyframe.scale);
                trackJson["keyframes"].push_back(keyJson);
            }
            root["tracks"].push_back(trackJson);
        }

        std::ofstream file(configPath_);
        if (file.is_open()) {
            file << root.dump(4);
        }
    }

    //=============================================================================
    // 再生
    //=============================================================================


    // ===== 再生を進める =====
    // 毎フレームの再生タイマーの進捗と適用
    void KeyframeAnimator::UpdatePlayback(BodyPartsManager* partsManager) {
        if (!isAnimationPlaying_ || !partsManager) return;

        // 固定デルタタイム(1/60秒)ベースでFPSに応じて蓄積バッファを増加
        animationFrameAccumulator_ += kFixedDeltaTime * static_cast<float>(animationFps_);

        // 蓄積が1フレーム分を超えたら実際の再生フレームを進行
        while (animationFrameAccumulator_ >= 1.0f) {
            animationFrameAccumulator_ -= 1.0f;
            ++animationCurrentFrame_;

            // タイムライン終端の判定
            if (animationCurrentFrame_ > animationEndFrame_) {
                if (isAnimationLooping_) {
                    animationCurrentFrame_ = animationStartFrame_; // ループ
                } else {
                    animationCurrentFrame_ = animationEndFrame_;
                    isAnimationPlaying_ = false; // 再生終了
                    break;
                }
            }
        }

        // 計算された現在フレームの状態をパーツマネージャーに反映
        ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
    }

    // ===== そのフレームの姿勢をパーツへ写す =====
    // 指定されたフレームにおけるアニメーション状態のサンプリングとパーツへの適用
    void KeyframeAnimator::ApplyAnimationAtFrame(int frame, BodyPartsManager* partsManager) {
        if (!partsManager) return;

        // 指定フレームを再生範囲内にクランプして現在値を同期
        animationCurrentFrame_ = std::clamp(frame, animationStartFrame_, animationEndFrame_);

        for (const PartAnimation& animation : animations_) {
            // 対象となるボーン（パーツ）を検索
            auto* part = partsManager->FindBodyPart(animation.partName);
            if (!part || !part->worldTransform || animation.keyframes.empty()) {
                continue;
            }

            // 指定フレーム時点のSRTを前後のキーから補間抽出
            AnimationKeyframe sample = SampleAnimation(animation, animationCurrentFrame_);

            // コピー禁止仕様のWorldTransformのパラメータメンバへ安全に代入
            part->worldTransform->translation_ = sample.translation;
            part->worldTransform->rotation_ = sample.rotation;
            part->worldTransform->scale_ = sample.scale;
        }
    }

    //=============================================================================
    // エディタ（ImGui）
    //=============================================================================


    // ===== アニメーションの編集の欄 =====
    // ImGuiでのインゲームアニメーションエディタ展開
    void KeyframeAnimator::DrawEditor(BodyPartsManager* partsManager) {
#ifdef _DEBUG
        if (!ImGui::TreeNode("Animation Editor")) return;

        // --- 各種再生コントロールボタン ---
        if (ImGui::Button(isAnimationPlaying_ ? "Pause" : "Play")) {
            isAnimationPlaying_ = !isAnimationPlaying_;
            animationFrameAccumulator_ = 0.0f;
        }
        ImGui::SameLine();
        if (ImGui::Button("Stop")) {
            isAnimationPlaying_ = false;
            animationCurrentFrame_ = animationStartFrame_;
            ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
        }
        ImGui::SameLine();
        if (ImGui::Button("Export Animation JSON")) {
            SaveConfig();
        }
        ImGui::SameLine();
        if (ImGui::Button("Import Animation JSON")) {
            LoadConfig();
            ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
        }

        // --- タイムラインの環境メタデータ設定 ---
        ImGui::Checkbox("Loop", &isAnimationLooping_);
        ImGui::DragInt("FPS", &animationFps_, 1.0f, 1, 120);
        animationFps_ = std::clamp(animationFps_, 1, 120);

        if (ImGui::DragInt("Start Frame", &animationStartFrame_, 1.0f, 0, animationEndFrame_)) {
            animationCurrentFrame_ = std::clamp(animationCurrentFrame_, animationStartFrame_, animationEndFrame_);
        }
        if (ImGui::DragInt("End Frame", &animationEndFrame_, 1.0f, animationStartFrame_ + 1, 10000)) {
            animationCurrentFrame_ = std::clamp(animationCurrentFrame_, animationStartFrame_, animationEndFrame_);
        }
        // タイムラインシークバー
        if (ImGui::DragInt("Timeline", &animationCurrentFrame_, 0.1f, animationStartFrame_, animationEndFrame_, "%d", ImGuiSliderFlags_AlwaysClamp)) {
            isAnimationPlaying_ = false; // シークバー操作時は再生を一時停止してプレビューを優先
            ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
        }

        if (partsManager) {
            const auto& bodyParts = partsManager->GetBodyParts();
            if (!bodyParts.empty()) {
                // --- 編集するパーツを選ぶ ---
                // キーフレームを挿入・編集したい対象のパーツを選択するドロップダウン
                selectedAnimationPartIndex_ = std::clamp(selectedAnimationPartIndex_, 0, static_cast<int>(bodyParts.size()) - 1);
                const char* preview = bodyParts[selectedAnimationPartIndex_].name.c_str();

                if (ImGui::BeginCombo("Selected Part", preview)) {
                    for (int index = 0; index < static_cast<int>(bodyParts.size()); ++index) {
                        bool selected = (selectedAnimationPartIndex_ == index);
                        if (ImGui::Selectable(bodyParts[index].name.c_str(), selected)) {
                            selectedAnimationPartIndex_ = index;
                        }
                    }
                    ImGui::EndCombo();
                }

                const std::string& selectedPartName = bodyParts[selectedAnimationPartIndex_].name;

                // --- キーフレーム編集コマンド群 ---
                if (ImGui::Button("Insert / Update Keyframe")) {
                    InsertOrUpdateKeyframe(partsManager, selectedPartName, animationCurrentFrame_);
                }
                ImGui::SameLine();
                if (ImGui::Button("Delete Keyframe")) {
                    DeleteKeyframe(selectedPartName, animationCurrentFrame_);
                }
                if (ImGui::Button("Insert Keyframe All Parts")) {
                    // 全パーツの現在のポーズを一斉に現在のフレームに焼き付けるコマンド
                    for (const auto& part : bodyParts) {
                        InsertOrUpdateKeyframe(partsManager, part.name, animationCurrentFrame_);
                    }
                }

                // --- 選択中パーツの登録済みキーフレームを一覧テーブルで可視化 ---
                PartAnimation* selectedAnimation = FindPartAnimation(selectedPartName);
                if (selectedAnimation && ImGui::BeginTable("Keyframes", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                    ImGui::TableSetupColumn("Frame");
                    ImGui::TableSetupColumn("Position");
                    ImGui::TableSetupColumn("Rotation");
                    ImGui::TableSetupColumn("Scale");
                    ImGui::TableHeadersRow();

                    for (AnimationKeyframe& keyframe : selectedAnimation->keyframes) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        // フレーム番号をクリックすると、その時間に即座にタイムラインをジャンプさせる
                        if (ImGui::Selectable(std::to_string(keyframe.frame).c_str(), animationCurrentFrame_ == keyframe.frame, ImGuiSelectableFlags_SpanAllColumns)) {
                            animationCurrentFrame_ = keyframe.frame;
                            ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
                        }
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Text("%.2f, %.2f, %.2f", keyframe.translation.x, keyframe.translation.y, keyframe.translation.z);
                        ImGui::TableSetColumnIndex(2);
                        ImGui::Text("%.2f, %.2f, %.2f", keyframe.rotation.x, keyframe.rotation.y, keyframe.rotation.z);
                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("%.2f, %.2f, %.2f", keyframe.scale.x, keyframe.scale.y, keyframe.scale.z);
                    }
                    ImGui::EndTable();
                }
            }
        }
        ImGui::TreePop();
#endif
    }

    //=============================================================================
    // キーフレームの編集
    //=============================================================================


    // ===== 今の姿勢をキーにする =====
    // 特定のパーツ・特定のフレームへ現在のポーズを割り当て、または更新
    void KeyframeAnimator::InsertOrUpdateKeyframe(BodyPartsManager* partsManager, const std::string& partName, int frame) {
        if (!partsManager) return;
        auto* part = partsManager->FindBodyPart(partName);
        if (!part || !part->worldTransform) return;

        PartAnimation* animation = FindPartAnimation(partName);
        // まだトラック自体が存在しない場合は、新規にトラックを生成して登録
        if (!animation) {
            PartAnimation newAnimation;
            newAnimation.partName = partName;
            animations_.push_back(std::move(newAnimation));
            animation = &animations_.back();
        }

        // 既に同じフレームにキーが存在していれば上書きして早期リターン
        for (AnimationKeyframe& keyframe : animation->keyframes) {
            if (keyframe.frame == frame) {
                keyframe.translation = part->worldTransform->translation_;
                keyframe.rotation = part->worldTransform->rotation_;
                keyframe.scale = part->worldTransform->scale_;
                return;
            }
        }

        // 同一フレームにキーが存在しなかった場合は新規追加し、ソート
        AnimationKeyframe keyframe;
        keyframe.frame = frame;
        keyframe.translation = part->worldTransform->translation_;
        keyframe.rotation = part->worldTransform->rotation_;
        keyframe.scale = part->worldTransform->scale_;
        animation->keyframes.push_back(keyframe);
        SortAnimationKeyframes(*animation);
    }

    // ===== 特定フレームのキー削除 =====
    void KeyframeAnimator::DeleteKeyframe(const std::string& partName, int frame) {
        PartAnimation* animation = FindPartAnimation(partName);
        if (!animation) return;

        // std::remove_if で消す物を後ろへ寄せ、erase でまとめて切り落とす
        animation->keyframes.erase(
            std::remove_if(animation->keyframes.begin(), animation->keyframes.end(), [frame](const AnimationKeyframe& key) {
                return key.frame == frame;
                }),
            animation->keyframes.end()
        );
    }

    // ===== キーをフレーム順に並べる =====
    // タイムライン探索を正常に行うためのキーフレーム昇順ソート
    void KeyframeAnimator::SortAnimationKeyframes(PartAnimation& animation) {
        std::sort(animation.keyframes.begin(), animation.keyframes.end(), [](const AnimationKeyframe& a, const AnimationKeyframe& b) {
            return a.frame < b.frame;
            });
    }

    //=============================================================================
    // 探す・求める
    //=============================================================================


    // ===== パーツ名からアニメーショントラックを検索 (ノンコンスト版) =====
    KeyframeAnimator::PartAnimation* KeyframeAnimator::FindPartAnimation(const std::string& partName) {
        for (PartAnimation& animation : animations_) {
            if (animation.partName == partName) return &animation;
        }
        return nullptr;
    }

    // ===== パーツ名からアニメーショントラックを検索 (コンスト版) =====
    const KeyframeAnimator::PartAnimation* KeyframeAnimator::FindPartAnimation(const std::string& partName) const {
        for (const PartAnimation& animation : animations_) {
            if (animation.partName == partName) return &animation;
        }
        return nullptr;
    }

    // ===== そのフレームの SRT を補間で求める =====
    // 指定された任意フレーム時間における中間のSRT値を計算（線形補間サンプリング）
    KeyframeAnimator::AnimationKeyframe KeyframeAnimator::SampleAnimation(const PartAnimation& animation, int frame) const {
        if (animation.keyframes.empty()) return {};

        // タイムラインの範囲外（先頭より前、あるいは末尾より後ろ）の場合はクランプして端の値を返す
        if (frame <= animation.keyframes.front().frame) return animation.keyframes.front();
        if (frame >= animation.keyframes.back().frame) return animation.keyframes.back();

        // 指定フレームを包み込む前後のキーフレームペアを検索
        for (size_t index = 0; index + 1 < animation.keyframes.size(); ++index) {
            const AnimationKeyframe& current = animation.keyframes[index];
            const AnimationKeyframe& next = animation.keyframes[index + 1];

            if (frame < current.frame || frame > next.frame) continue;

            // 2つのキーフレーム間の内分比 t (0.0f ～ 1.0f) を計算
            const float range = static_cast<float>(next.frame - current.frame);
            const float t = range > 0.0f ? static_cast<float>(frame - current.frame) / range : 0.0f;

            // 各要素を線形補間してブレンド
            AnimationKeyframe sample;
            sample.frame = frame;
            sample.translation = LerpVector3(current.translation, next.translation, t);
            sample.rotation = LerpVector3(current.rotation, next.rotation, t);
            sample.scale = LerpVector3(current.scale, next.scale, t);
            return sample;
        }

        return animation.keyframes.back();
    }
}