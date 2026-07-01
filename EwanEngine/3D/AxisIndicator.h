#pragma once
#include <d3d12.h>
#include <memory>
#include "Model.h"
#include "Camera.h"
#include "WorldTransform.h"
#include "EwanEngine\Math\MyMath.h"

namespace EwanEngine {
    class AxisIndicator {
    public:
        // シングルトンインスタンスの取得
        static AxisIndicator* GetInstance();

        // 初期化
        void Initialize();

        void Finalize();

        // 描画
        void Draw();

        // 表示切り替え
        void SetVisible(bool isVisible) { isVisible_ = isVisible; }

        // トレースするカメラのセット
        void SetTargetCamera(const Camera* targetCamera) { targetCamera_ = targetCamera; }

    private:
        AxisIndicator() = default;
        ~AxisIndicator() = default;
        AxisIndicator(const AxisIndicator&) = delete;
        AxisIndicator& operator=(const AxisIndicator&) = delete;

        std::unique_ptr<EwanEngine::Model> model_;

        // 軸表示専用のトランスフォームとカメラ
        std::unique_ptr<EwanEngine::WorldTransform> worldTransform_;
        std::unique_ptr<EwanEngine::Camera> camera_;

        // 追従するメインカメラへのポインタ
        const Camera* targetCamera_ = nullptr;

        bool isVisible_ = false;

        // --- 設定値 ---
        // kClientWidth は削除（DirectXCommon::GetWidth() で動的に取得する）
        const float kViewPortSize = 120.0f;
        const float kMargin = 20.0f;
        const float kCameraDistance = 5.0f;
    };
}