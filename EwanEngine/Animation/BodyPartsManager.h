#pragma once
#include"Math/MyMath.h"
#include <string>
#include <vector>
#include <memory>
#include <unordered_set>

namespace EwanEngine {

    // 前方宣言
    class Model;
    class WorldTransform;
    class Camera;

    class BodyPartsManager {
    public:
        struct BodyPart {
            std::string name;
            std::string modelName;
            std::string parentName;
            std::unique_ptr<EwanEngine::Model> model;
            std::unique_ptr<EwanEngine::WorldTransform> worldTransform;
        };

        BodyPartsManager();
        ~BodyPartsManager() = default;

        // configPath を指定して初期化。root は親となるトランスフォーム
        void Initialize(EwanEngine::WorldTransform* rootTransform, const std::string& configPath);
        void Update();
        void Draw(const EwanEngine::Camera& camera);
        void DrawEditor(); // ImGuiでのパーツエディタ

        void LoadConfig();
        void SaveConfig() const;
        void SetColor(const MyMath::Vector4& color);

        BodyPart* FindBodyPart(const std::string& name);
        const BodyPart* FindBodyPart(const std::string& name) const;
        MyMath::Matrix4x4 GetPartWorldMatrix(const std::string& partName) const;
        const std::vector<BodyPart>& GetBodyParts() const { return bodyParts_; }

    private:
        void BuildDefaultBodyParts();
        void ResolveBodyPartParents();

        std::vector<BodyPart> bodyParts_;
        EwanEngine::WorldTransform* rootTransform_ = nullptr;
        std::string configPath_;
    };
}
