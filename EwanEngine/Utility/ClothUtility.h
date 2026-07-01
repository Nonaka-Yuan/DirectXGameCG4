#pragma once
#include "EwanEngine.h"
#include <memory>
#include <functional>
#include <vector>

namespace EwanEngine {

    struct ClothSphereCollider {
        MyMath::Sphere sphere = { {0.0f, 0.0f, 0.0f}, 1.0f };
        bool isLocal = true; 
    };

    struct ClothAABBCollider {
        MyMath::AABB aabb = { {-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f} };
        bool isLocal = false; 
    };

    struct ClothOBBCollider {
        MyMath::OBB obb = { {0.0f, 0.0f, 0.0f}, {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}, {1.0f, 1.0f, 1.0f} };
        MyMath::Vector3 rotation = { 0.0f, 0.0f, 0.0f }; 
        bool isLocal = false;
        std::string targetPartName = "";
    };

    // コライダーの設定をまとめた構造体
    struct ClothColliderData {
        std::vector<ClothSphereCollider> spheres;
        std::vector<ClothAABBCollider> aabbs;
        std::vector<ClothOBBCollider> obbs;
    };

    // シミュレーションやデバッグ描画の設定をまとめた構造体
    struct ClothSimulationData {
        float dt = 0.016f;
        MyMath::Vector3 gravity = { 0.0f, -9.8f, 0.0f };

        MyMath::Vector2 size = { 4.0f, 4.0f };
        int div = 16;

        bool drawPolygon = true;
        bool drawWireStruct = false;
        bool drawWireShear = false;
        bool drawWireBend = false;

        int selectedX = 0;
        int selectedY = 0;
    };

    using PartMatrixProvider = std::function<MyMath::Matrix4x4(const std::string&)>;

    class ClothUtility {
    public:
        // 1. 当たり判定（衝突解決）用のラムダ式を生成する関数
        static void ResolveCollision(
            MyMath::Vector3& worldPos,
            const ClothColliderData& colliders,
            const MyMath::Matrix4x4& matWorld,
            const MyMath::Matrix4x4& matInverse,
            const PartMatrixProvider& matrixProvider = nullptr
        );

        // 1. 当たり判定（衝突解決）用のラムダ式を生成する関数
        static std::function<void(MyMath::Vector3&)> CreateCollisionResolver(
            const ClothColliderData& colliders,
            const MyMath::Matrix4x4& matWorld,
            const MyMath::Matrix4x4& matInverse,
            const PartMatrixProvider& matrixProvider = nullptr
        );

        // 2. ImGuiでのデバッグUIを描画・処理する関数
        static void DrawDebugUI(
            const char* windowName,
            std::unique_ptr<Model>& clothModel,
            WorldTransform& transform,
            ClothSimulationData& simData,
            ClothColliderData& colliders
        );

        // 3. 選択マーカーやコライダーのワイヤーフレームを描画する関数
        static void DrawDebugPrimitives(
            const Model* clothModel,
            const WorldTransform& transform,
            const ClothSimulationData& simData,
            const ClothColliderData& colliders,
            const PartMatrixProvider& matrixProvider = nullptr
        );

        static void SaveConfig(
            const std::string& filePath,
            const ClothSimulationData& simData,
            const ClothColliderData& colliderData,
            const WorldTransform& transform,
            Model* clothModel = nullptr
        );

        // 設定をJSONファイルから読み込む（ファイルがない場合はfalseを返す）
        static bool LoadConfig(
            const std::string& filePath,
            ClothSimulationData& simData,
            ClothColliderData& colliderData,
            WorldTransform& transform,
            Model* clothModel = nullptr
        );
    };

}