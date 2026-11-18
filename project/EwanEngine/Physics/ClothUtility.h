#pragma once
#include <memory>
#include <functional>
#include <vector>
#include <string>

#include "Math/MyMath.h"
#include "Base/FrameTimer.h"
#include "3D/Model.h"
#include "2D/Particle2D.h"

namespace EwanEngine {

    // 前方宣言
    class WorldTransform;

    //=============================================================================
    // 球のコライダー
    //=============================================================================


    /// <summary>
    /// 布と衝突する球体（Sphere）コライダー構造体[cite: 8]
    /// </summary>
    struct ClothSphereCollider {
        MyMath::Sphere sphere = { {0.0f, 0.0f, 0.0f}, 1.0f }; // 中心座標と半径[cite: 8]
        bool isLocal = true;                                   // 布のローカル空間に追従するかどうか[cite: 8]
    };

    //=============================================================================
    // AABB のコライダー
    //=============================================================================


    /// <summary>
    /// 布と衝突する軸平行境界ボックス（AABB）コライダー構造体[cite: 8]
    /// </summary>
    struct ClothAABBCollider {
        MyMath::AABB aabb = { {-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f} }; // 最小・最大座標[cite: 8]
        bool isLocal = false;                                              // 布のローカル空間に追従するかどうか[cite: 8]
    };

    //=============================================================================
    // OBB のコライダー
    //=============================================================================


    /// <summary>
    /// 布と衝突する有向境界ボックス（OBB）コライダー構造体[cite: 8]
    /// </summary>
    struct ClothOBBCollider {
        // 向きは std::array なので、3本の並びをもう一重の {} で包む
        MyMath::OBB obb = { {0.0f, 0.0f, 0.0f}, { { {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f} } }, {1.0f, 1.0f, 1.0f} }; // 中心、各軸の向き、半サイズ[cite: 8]
        MyMath::Vector3 rotation = { 0.0f, 0.0f, 0.0f }; // オイラー角による回転（ImGuiでの操作・JSON保存用）[cite: 8]
        bool isLocal = false;                            // 特定のパーツ、あるいは布に追従するかどうか[cite: 8]
        std::string targetPartName = "";                 // 追従対象のキャラクタパーツ名（空文字なら布自身に追従）[cite: 8]
    };

    //=============================================================================
    // コライダーの入れ物
    //=============================================================================


    /// <summary>
    /// 布シミュレーションで使用するコライダーを一括管理するコンテナ[cite: 8]
    /// </summary>
    struct ClothColliderData {
        std::vector<ClothSphereCollider> spheres; // 登録された全Sphereコライダー[cite: 8]
        std::vector<ClothAABBCollider> aabbs;     // 登録された全AABBコライダー[cite: 8]
        std::vector<ClothOBBCollider> obbs;       // 登録された全OBBコライダー[cite: 8]
    };

    //=============================================================================
    // シミュレーションの設定
    //=============================================================================


    /// <summary>
    /// シミュレーションパラメータやデバッグ描画のオプション[cite: 8]
    /// </summary>
    struct ClothSimulationData {
        float dt = kFixedDeltaTime;                 // 1フレームあたりのシミュレーション時間（更新は60Hz固定なので、その1回ぶん）
        MyMath::Vector3 gravity = { 0.0f, -9.8f, 0.0f }; // 重力加速度[cite: 8]

        MyMath::Vector2 size = { 4.0f, 4.0f };       // 布の縦横サイズ[cite: 8]
        int div = 16;                               // 布の分割数（格子サイズ）[cite: 8]

        // 描画関連のフラグ[cite: 8]
        bool drawPolygon = true;                    // ポリゴン（面）を描画するか[cite: 8]
        bool drawWireStruct = false;                // 構成バネ（Structural）のワイヤーフレームを描画するか[cite: 8]
        bool drawWireShear = false;                 // せん断バネ（Shear）のワイヤーフレームを描画するか[cite: 8]
        bool drawWireBend = false;                  // 曲げバネ（Bending）のワイヤーフレームを描画するか[cite: 8]

        // デバッグ操作用に現在選択されている格子のインデックス[cite: 8]
        int selectedX = 0;                          //[cite: 8]
        int selectedY = 0;                          //[cite: 8]
    };

    //=============================================================================
    // 布の補助処理
    //=============================================================================


    // 特定のキャラクターパーツ名から、その関節のワールド行列を取得するための関数型（コールバック）[cite: 8]
    using PartMatrixProvider = std::function<MyMath::Matrix4x4(const std::string&)>;

    /// <summary>
    /// 布シミュレーションの補助処理（衝突解決、風、デバッグ描画、入出力）を行うユーティリティクラス[cite: 8]
    /// </summary>
    class ClothUtility {
    public:
        // --- 衝突 ---
        /// <summary>
        /// ワールド座標系の1点に対して、全コライダーとの衝突判定を行い、めり込みを解決（押し戻し）する[cite: 8]
        /// </summary>
        static void ResolveCollision(
            MyMath::Vector3& worldPos,
            const ClothColliderData& colliders,
            const MyMath::Matrix4x4& matWorld,
            const MyMath::Matrix4x4& matInverse,
            const PartMatrixProvider& matrixProvider = nullptr
        );

        /// <summary>
        /// 【超重要・最適化】頂点シミュレーションループ内で高速に動く衝突解決用の関数オブジェクト（ラムダ）を生成する
        /// ※ 毎フレーム1回呼び出し、得られたラムダを数千回ある頂点ループに引き渡すことで高負荷処理をスキップできる[cite: 8]
        /// </summary>
        static std::function<void(MyMath::Vector3&)> CreateCollisionResolver(
            const ClothColliderData& colliders,
            const MyMath::Matrix4x4& matWorld,
            const MyMath::Matrix4x4& matInverse,
            const PartMatrixProvider& matrixProvider = nullptr
        );

        // --- 風 ---
        /// <summary>
        /// 風の視覚効果を表現するための2D/3Dパーティクルエフェクトを生成・初期化する[cite: 8]
        /// </summary>
        static std::unique_ptr<Particle2D> CreateWindParticleEffect(
            uint32_t textureHandle,
            Particle2D::Emitter& windEmitter,
            uint32_t maxInstanceCount = 200
        );

        /// <summary>
        /// 風フィールドの状態（強さや揺らぎなど）に合わせてパーティクルエミッターの位置や初速を動的に更新する[cite: 8]
        /// </summary>
        static void UpdateWindParticle(
            const ClothWindField& windField,
            const MyMath::Matrix4x4& clothWorldMatrix,
            Particle2D::Emitter& windEmitter,
            Particle2D* windParticleEffect
        );

        /// <summary>
        /// 開発用に、風のエリア（AABB）や風向きのベクトルを3D空間上にワイヤーフレームとして描画する[cite: 8]
        /// </summary>
        static void DrawDebugWindField(
            const ClothWindField& windField,
            const MyMath::Matrix4x4& clothWorldMatrix,
            const Particle2D::Emitter& windEmitter
        );

        // --- デバッグの表示（ImGui・線） ---
        /// <summary>
        /// ImGuiを用いたデバッグUIウィンドウを描画する（布の各種バネ定数、コライダー追加、風設定など）[cite: 8]
        /// </summary>
        static void DrawDebugUI(
            const char* windowName,
            std::unique_ptr<Model>& clothModel,
            WorldTransform& transform,
            ClothSimulationData& simData,
            ClothColliderData& colliders,
            ClothWindField& windField,
            Particle2D::Emitter& windEmitter,
            Particle2D* windParticleEffect = nullptr
        );

        /// <summary>
        /// コライダーの形状や、現在選択されている布の頂点マーカーを3D空間に直接ワイヤーフレーム描画する[cite: 8]
        /// </summary>
        static void DrawDebugPrimitives(
            const Model* clothModel,
            const WorldTransform& transform,
            const ClothSimulationData& simData,
            const ClothColliderData& colliders,
            const PartMatrixProvider& matrixProvider = nullptr
        );

        // --- 保存・読み込み ---
        /// <summary>
        /// 布の設定、トランスフォーム、コライダー情報、および頂点の固定状態等をJSONファイルに保存する[cite: 8]
        /// </summary>
        static void SaveConfig(
            const std::string& filePath,
            const ClothSimulationData& simData,
            const ClothColliderData& colliderData,
            const WorldTransform& transform,
            Model* clothModel = nullptr
        );

        /// <summary>
        /// JSONファイルから設定をロードし、ゲーム内の構造体に流し込む[cite: 8]
        /// </summary>
        static bool LoadConfig(
            const std::string& filePath,
            ClothSimulationData& simData,
            ClothColliderData& colliderData,
            WorldTransform& transform,
            Model* clothModel = nullptr
        );
    };

}