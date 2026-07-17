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

    std::unique_ptr<EwanEngine::Model> sphereModel_;
    EwanEngine::WorldTransform sphereTransform_;

    std::unique_ptr<EwanEngine::Model> teapotModel_;
    EwanEngine::WorldTransform teapotTransform_;

    std::unique_ptr<EwanEngine::Model> multiMeshModel_;
    std::unique_ptr<EwanEngine::Model> multiMaterialModel_;
    std::unique_ptr<EwanEngine::Model> suzanneModel_;
    std::unique_ptr<EwanEngine::Model> bunnyModel_;

    EwanEngine::WorldTransform slotTransform1_;
    EwanEngine::WorldTransform slotTransform2_;
    int slotModelIndex1_ = 0; // ImGuiコンボの選択インデックス
    int slotModelIndex2_ = 0;

    // インデックスから対応するModelポインタを取得するヘルパー
    EwanEngine::Model* GetModelBySlotIndex(int index) const;

    // 指定モデルのマテリアル編集UIを描画する共通ヘルパー
    void DrawMaterialEditor(const std::string& label, EwanEngine::Model* model);

    bool IsPadButtonTriggered(WORD button, int32_t padIndex = 0) const;

    EwanEngine::Audio::SoundData padBubbleSE_{};
    EwanEngine::Audio::SoundData padDesideSE_{};
    EwanEngine::Audio::SoundData padPiyoSE_{};
    EwanEngine::Audio::SoundData padDoSE_{};

    std::unique_ptr<EwanEngine::Sprite> sprite_;
    EwanEngine::WorldTransform spriteTransform_;

    EwanEngine::BodyPartsManager bodyPartsManager_;
    EwanEngine::KeyframeAnimator keyframeAnimator_;

    static constexpr const char* kBodyPartsConfigPath_ = "resources/player_parts_config.json";
    static constexpr const char* kAnimationConfigPath_ = "resources/player_animation.json";

    uint32_t textureHandle_ = 0u;
    uint32_t ringTextureHandle_ = 0u;
    uint32_t uvCheckerHandle_ = 0u;

    // 通常のパーティクルエフェクト
    std::unique_ptr<EwanEngine::Particle2D> particleEffect_;
    EwanEngine::Particle2D::Emitter emitter_;
    EwanEngine::Particle2D::AccelerationField accelerationField_;

    // 風フィールド用パーティクルエフェクト
    std::unique_ptr<EwanEngine::Particle2D> windParticleEffect_;
    EwanEngine::Particle2D::Emitter windEmitter_;

    // GPU Particle 動作確認用
    std::unique_ptr<EwanEngine::GPUParticle> gpuParticleTest_;

    EwanEngine::Input* input_ = nullptr;
    EwanEngine::ObjectColor color_;

    std::unique_ptr<EwanEngine::Model> clothModel_ = nullptr;
    EwanEngine::WorldTransform clothWorldTransform_;

    EwanEngine::ClothSimulationData clothSimData_;
    EwanEngine::ClothColliderData clothColliderData_;
    EwanEngine::ClothWindField clothWindField_;

    std::unique_ptr<EwanEngine::Primitive> ringEffect_;
    std::unique_ptr<EwanEngine::Primitive> cylinderEffect_;

};