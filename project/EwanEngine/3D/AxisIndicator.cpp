#include "AxisIndicator.h"

#include <numbers>

#include "EwanEngine\Base\GraphicsDevice.h"
#include "Base/AssetPath.h"

using namespace EwanEngine;
using namespace MyMath;

namespace EwanEngine {
    //=============================================================================
    // 初期化・終了
    //=============================================================================


    // ===== ただ1つの置き場所を返す =====
    AxisIndicator* AxisIndicator::GetInstance() {
        static AxisIndicator instance;
        return &instance;
    }

    // ===== 軸のモデルと専用カメラを用意する =====
    void AxisIndicator::Initialize() {
        // エンジンの素材なので、ゲームの resources/ ではなくエンジンのフォルダから読む
        model_ = Model::CreateFromFile(EngineAsset("resources/axis"), "axis.obj");

        worldTransform_ = std::make_unique<WorldTransform>();
        worldTransform_->Initialize();
        camera_ = std::make_unique<Camera>();
        camera_->Initialize();

        camera_->fovAngleY = 45.0f * std::numbers::pi_v<float> / 180.0f;
        camera_->aspectRatio = 1.0f;
        camera_->nearZ = 0.1f;
        camera_->farZ = 100.0f;
        camera_->UpdateProjectionMatrix();
        camera_->TransferMatrix();
    }

    // ===== 持っている物を捨てる =====
    void AxisIndicator::Finalize() {
        model_.reset();
        worldTransform_.reset();
        camera_.reset();
    }

    //=============================================================================
    // 描画
    //=============================================================================


    // ===== 画面の右上に軸を描く =====
    void AxisIndicator::Draw() {
        if (!isVisible_ || !targetCamera_) return;

        // --- 1. 描画の直前に専用カメラの行列を更新する ---
        worldTransform_->UpdateMatrix();
        worldTransform_->TransferMatrix();

        // メインカメラのビュー行列から平行移動（4 行目）を消し、向きだけを写す。
        // そのうえで軸の前に kCameraDistance だけ離して置くと、軸はいつも画面の中央に、カメラと同じ向きで見える
        MyMath::Matrix4x4 viewRotOnly = targetCamera_->matView;
        viewRotOnly.m[3][0] = 0.0f;
        viewRotOnly.m[3][1] = 0.0f;
        viewRotOnly.m[3][2] = 0.0f;
        viewRotOnly.m[3][3] = 1.0f;

        MyMath::Matrix4x4 translate = MyMath::MakeTranslateMatrix({ 0.0f, 0.0f, kCameraDistance });
        camera_->matView = MyMath::Multiply(viewRotOnly, translate);
        camera_->TransferMatrix();

        // --- 2. 描画処理 ---
        auto commandList = GraphicsDevice::GetInstance()->GetCommandList();

        // 現在の実際のウィンドウ幅を動的に取得（フルスクリーン対応）
        const float clientWidth = static_cast<float>(GraphicsDevice::GetInstance()->GetWidth());

        D3D12_VIEWPORT viewport{};
        viewport.Width = kViewPortSize;
        viewport.Height = kViewPortSize;
        viewport.TopLeftX = clientWidth - kViewPortSize - kMargin; // 常に右端から計算
        viewport.TopLeftY = kMargin;
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;

        D3D12_RECT scissorRect{};
        scissorRect.left = static_cast<LONG>(viewport.TopLeftX);
        scissorRect.right = static_cast<LONG>(viewport.TopLeftX + kViewPortSize);
        scissorRect.top = static_cast<LONG>(viewport.TopLeftY);
        scissorRect.bottom = static_cast<LONG>(viewport.TopLeftY + kViewPortSize);

        commandList->RSSetViewports(1, &viewport);
        commandList->RSSetScissorRects(1, &scissorRect);

        model_->Draw(*worldTransform_, *camera_);
    }
}