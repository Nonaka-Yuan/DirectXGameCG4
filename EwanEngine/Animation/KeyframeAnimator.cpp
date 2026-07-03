#include "KeyframeAnimator.h"
#include "BodyPartsManager.h"
#include "3D/WorldTransform.h"
#include "Debug/ImGuiManager.h"
#include "Math/JsonConverter.h"
#include <fstream>
#include "externals/nlohmann/json.hpp"

using namespace MyMath;

namespace EwanEngine {

    Vector3 LerpVector3(const Vector3& a, const Vector3& b, float t) {
        return {
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t
        };
    }


    KeyframeAnimator::KeyframeAnimator() {}

    void KeyframeAnimator::Initialize(const std::string& configPath) {
        configPath_ = configPath;
        LoadConfig();
    }

    void KeyframeAnimator::LoadConfig() {
        animations_.clear();

        std::ifstream file(configPath_);
        if (!file.is_open()) return;

        try {
            nlohmann::json root;
            file >> root;

            animationStartFrame_ = root.value("startFrame", animationStartFrame_);
            animationEndFrame_ = root.value("endFrame", animationEndFrame_);
            if (animationEndFrame_ <= animationStartFrame_) {
                animationEndFrame_ = animationStartFrame_ + 1;
            }
            animationFps_ = (std::max)(1, root.value("fps", animationFps_));
            animationCurrentFrame_ = std::clamp(root.value("currentFrame", animationStartFrame_), animationStartFrame_, animationEndFrame_);
            isAnimationLooping_ = root.value("loop", isAnimationLooping_);

            if (!root.contains("tracks") || !root.at("tracks").is_array()) return;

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

                SortAnimationKeyframes(animation);
                animations_.push_back(animation);
            }
        } catch (...) {
            animations_.clear();
        }
    }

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

    void KeyframeAnimator::UpdatePlayback(BodyPartsManager* partsManager) {
        if (!isAnimationPlaying_ || !partsManager) return;

        const float deltaTime = 1.0f / 60.0f;
        animationFrameAccumulator_ += deltaTime * static_cast<float>(animationFps_);

        while (animationFrameAccumulator_ >= 1.0f) {
            animationFrameAccumulator_ -= 1.0f;
            ++animationCurrentFrame_;

            if (animationCurrentFrame_ > animationEndFrame_) {
                if (isAnimationLooping_) {
                    animationCurrentFrame_ = animationStartFrame_;
                } else {
                    animationCurrentFrame_ = animationEndFrame_;
                    isAnimationPlaying_ = false;
                    break;
                }
            }
        }

        ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
    }

    void KeyframeAnimator::ApplyAnimationAtFrame(int frame, BodyPartsManager* partsManager) {
        if (!partsManager) return;

        animationCurrentFrame_ = std::clamp(frame, animationStartFrame_, animationEndFrame_);

        for (const PartAnimation& animation : animations_) {
            auto* part = partsManager->FindBodyPart(animation.partName);
            if (!part || !part->worldTransform || animation.keyframes.empty()) {
                continue;
            }

            AnimationKeyframe sample = SampleAnimation(animation, animationCurrentFrame_);
            part->worldTransform->translation_ = sample.translation;
            part->worldTransform->rotation_ = sample.rotation;
            part->worldTransform->scale_ = sample.scale;
        }
    }

    void KeyframeAnimator::DrawEditor(BodyPartsManager* partsManager) {
#ifdef _DEBUG
        if (!ImGui::TreeNode("Animation Editor")) return;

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

        ImGui::Checkbox("Loop", &isAnimationLooping_);
        ImGui::DragInt("FPS", &animationFps_, 1.0f, 1, 120);
        animationFps_ = std::clamp(animationFps_, 1, 120);

        if (ImGui::DragInt("Start Frame", &animationStartFrame_, 1.0f, 0, animationEndFrame_)) {
            animationCurrentFrame_ = std::clamp(animationCurrentFrame_, animationStartFrame_, animationEndFrame_);
        }
        if (ImGui::DragInt("End Frame", &animationEndFrame_, 1.0f, animationStartFrame_ + 1, 10000)) {
            animationCurrentFrame_ = std::clamp(animationCurrentFrame_, animationStartFrame_, animationEndFrame_);
        }
        if (ImGui::SliderInt("Timeline", &animationCurrentFrame_, animationStartFrame_, animationEndFrame_)) {
            isAnimationPlaying_ = false;
            ApplyAnimationAtFrame(animationCurrentFrame_, partsManager);
        }

        if (partsManager) {
            const auto& bodyParts = partsManager->GetBodyParts();
            if (!bodyParts.empty()) {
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

                if (ImGui::Button("Insert / Update Keyframe")) {
                    InsertOrUpdateKeyframe(partsManager, selectedPartName, animationCurrentFrame_);
                }
                ImGui::SameLine();
                if (ImGui::Button("Delete Keyframe")) {
                    DeleteKeyframe(selectedPartName, animationCurrentFrame_);
                }
                if (ImGui::Button("Insert Keyframe All Parts")) {
                    for (const auto& part : bodyParts) {
                        InsertOrUpdateKeyframe(partsManager, part.name, animationCurrentFrame_);
                    }
                }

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

    void KeyframeAnimator::InsertOrUpdateKeyframe(BodyPartsManager* partsManager, const std::string& partName, int frame) {
        if (!partsManager) return;
        auto* part = partsManager->FindBodyPart(partName);
        if (!part || !part->worldTransform) return;

        PartAnimation* animation = FindPartAnimation(partName);
        if (!animation) {
            PartAnimation newAnimation;
            newAnimation.partName = partName;
            animations_.push_back(std::move(newAnimation));
            animation = &animations_.back();
        }

        for (AnimationKeyframe& keyframe : animation->keyframes) {
            if (keyframe.frame == frame) {
                keyframe.translation = part->worldTransform->translation_;
                keyframe.rotation = part->worldTransform->rotation_;
                keyframe.scale = part->worldTransform->scale_;
                return;
            }
        }

        AnimationKeyframe keyframe;
        keyframe.frame = frame;
        keyframe.translation = part->worldTransform->translation_;
        keyframe.rotation = part->worldTransform->rotation_;
        keyframe.scale = part->worldTransform->scale_;
        animation->keyframes.push_back(keyframe);
        SortAnimationKeyframes(*animation);
    }

    void KeyframeAnimator::DeleteKeyframe(const std::string& partName, int frame) {
        PartAnimation* animation = FindPartAnimation(partName);
        if (!animation) return;

        animation->keyframes.erase(
            std::remove_if(animation->keyframes.begin(), animation->keyframes.end(), [frame](const AnimationKeyframe& key) {
                return key.frame == frame;
                }),
            animation->keyframes.end()
        );
    }

    void KeyframeAnimator::SortAnimationKeyframes(PartAnimation& animation) {
        std::sort(animation.keyframes.begin(), animation.keyframes.end(), [](const AnimationKeyframe& a, const AnimationKeyframe& b) {
            return a.frame < b.frame;
            });
    }

    KeyframeAnimator::PartAnimation* KeyframeAnimator::FindPartAnimation(const std::string& partName) {
        for (PartAnimation& animation : animations_) {
            if (animation.partName == partName) return &animation;
        }
        return nullptr;
    }

    const KeyframeAnimator::PartAnimation* KeyframeAnimator::FindPartAnimation(const std::string& partName) const {
        for (const PartAnimation& animation : animations_) {
            if (animation.partName == partName) return &animation;
        }
        return nullptr;
    }

    KeyframeAnimator::AnimationKeyframe KeyframeAnimator::SampleAnimation(const PartAnimation& animation, int frame) const {
        if (animation.keyframes.empty()) return {};

        if (frame <= animation.keyframes.front().frame) return animation.keyframes.front();
        if (frame >= animation.keyframes.back().frame) return animation.keyframes.back();

        for (size_t index = 0; index + 1 < animation.keyframes.size(); ++index) {
            const AnimationKeyframe& current = animation.keyframes[index];
            const AnimationKeyframe& next = animation.keyframes[index + 1];

            if (frame < current.frame || frame > next.frame) continue;

            const float range = static_cast<float>(next.frame - current.frame);
            const float t = range > 0.0f ? static_cast<float>(frame - current.frame) / range : 0.0f;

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