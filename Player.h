#pragma once
#include "EwanEngine.h"
#include <memory>
#include <string>

class Player {
public:
    Player();
    ~Player();

    void Initialize(EwanEngine::Model* playerModel, EwanEngine::Camera* camera, const MyMath::Vector3& position);

    void Update();
    void Draw(const EwanEngine::Camera& camera);
    void DrawParticle(const EwanEngine::Camera& camera);

    MyMath::Vector3 GetWorldPosition();

private:
    MyMath::Vector2 ProjectToScreen(const MyMath::Vector3& worldPosition) const;
    MyMath::Matrix4x4 GetPartWorldMatrix(const std::string& partName) const;

    EwanEngine::Camera* camera_ = nullptr;
    EwanEngine::WorldTransform worldTransform_;
    EwanEngine::Model* model_ = nullptr;

    bool IsPadButtonTriggered(WORD button, int32_t padIndex = 0) const;

    EwanEngine::BodyPartsManager bodyPartsManager_;
    EwanEngine::KeyframeAnimator keyframeAnimator_;

    static constexpr const char* kBodyPartsConfigPath_ = "resources/player_parts_config.json";
    static constexpr const char* kAnimationConfigPath_ = "resources/player_animation.json";

    uint32_t textureHandle_ = 0u;

    // GPU Particle 動作確認用
    /*std::unique_ptr<EwanEngine::GPUParticle> gpuParticleTest_;*/

    EwanEngine::Input* input_ = nullptr;
    EwanEngine::ObjectColor color_;


};