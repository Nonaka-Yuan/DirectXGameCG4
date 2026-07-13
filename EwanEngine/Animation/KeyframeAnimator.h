#pragma once
#include"Math/MyMath.h"
#include <string>
#include <vector>
#include <algorithm>

namespace EwanEngine {

    // 前方宣言
    class BodyPartsManager;

    class KeyframeAnimator {
    public:
        struct AnimationKeyframe {
            int frame = 0;
            MyMath::Vector3 translation = { 0.0f, 0.0f, 0.0f };
            MyMath::Vector3 rotation = { 0.0f, 0.0f, 0.0f };
            MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };
        };

        struct PartAnimation {
            std::string partName;
            std::vector<AnimationKeyframe> keyframes;
        };

        KeyframeAnimator();
        ~KeyframeAnimator() = default;

        void Initialize(const std::string& configPath);

        // 再生状態を更新し、パーツマネージャーに適用する
        void UpdatePlayback(BodyPartsManager* partsManager);

        // 指定フレームのアニメーションを適用する
        void ApplyAnimationAtFrame(int frame, BodyPartsManager* partsManager);

        // ImGuiでのアニメーションエディタ
        void DrawEditor(BodyPartsManager* partsManager);

        void LoadConfig();
        void SaveConfig() const;

    private:
        void InsertOrUpdateKeyframe(BodyPartsManager* partsManager, const std::string& partName, int frame);
        void DeleteKeyframe(const std::string& partName, int frame);
        void SortAnimationKeyframes(PartAnimation& animation);
        PartAnimation* FindPartAnimation(const std::string& partName);
        const PartAnimation* FindPartAnimation(const std::string& partName) const;
        AnimationKeyframe SampleAnimation(const PartAnimation& animation, int frame) const;

        std::vector<PartAnimation> animations_;
        std::string configPath_;

        int selectedAnimationPartIndex_ = 0;
        int animationCurrentFrame_ = 0;
        int animationStartFrame_ = 0;
        int animationEndFrame_ = 120;
        int animationFps_ = 30;
        bool isAnimationPlaying_ = false;
        bool isAnimationLooping_ = true;
        float animationFrameAccumulator_ = 0.0f;
    };
}