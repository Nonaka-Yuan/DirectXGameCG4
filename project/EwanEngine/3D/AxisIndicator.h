#pragma once
#include <memory>

#include <d3d12.h>

#include "Model.h"
#include "Camera.h"
#include "WorldTransform.h"

namespace EwanEngine {
    /// <summary>
    /// メインカメラの向きに連動して、画面右上に3D空間のXYZ軸を描画するシングルトンクラス。
    /// </summary>
    class AxisIndicator {
    public:
        /// <summary>
        /// AxisIndicatorのシングルトンインスタンスを取得します。
        /// </summary>
        /// <returns>AxisIndicatorのインスタンスポインタ</returns>
        static AxisIndicator* GetInstance();

        /// <summary>
        /// 軸表示用のモデル、トランスフォーム、専用カメラの初期化を行います。
        /// </summary>
        void Initialize();

        /// <summary>
        /// 確保したリソース（モデル、トランスフォーム、カメラ）を解放し、終了処理を行います。
        /// </summary>
        void Finalize();

        /// <summary>
        /// 軸の描画を行います。
        /// 対象のカメラがセットされており、かつ表示フラグが有効な場合のみ描画されます。
        /// </summary>
        /// <remarks>
        /// ウィンドウサイズの変更（フルスクリーン化など）に対応するため、
        /// 描画時に現在の画面幅を動的に取得し、常に画面右上に配置されるようビューポートを計算します。
        /// </remarks>
        void Draw();

        /// <summary>
        /// 軸インジケーターの表示・非表示を切り替えます。
        /// </summary>
        /// <param name="isVisible">表示する場合はtrue、非表示にする場合はfalse</param>
        void SetVisible(bool isVisible) { isVisible_ = isVisible; }

        /// <summary>
        /// 軸の回転を同期させる（トレースする）対象のメインカメラを設定します。
        /// </summary>
        /// <param name="targetCamera">追従対象となるカメラへのポインタ</param>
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
        // kClientWidth は削除（GraphicsDevice::GetWidth() で動的に取得する）
        const float kViewPortSize = 120.0f;
        const float kMargin = 20.0f;
        const float kCameraDistance = 5.0f;
    };
}