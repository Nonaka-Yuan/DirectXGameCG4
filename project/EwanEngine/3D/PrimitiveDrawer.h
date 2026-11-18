#pragma once
#include <array>
#include <memory>
#include <string>
#include <cstdint>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/PerFrameBuffer.h"
#include "Graphics/FrameConstant.h"
#include "Graphics/GraphicsPipeline.h"
#include "3D/Camera.h"
#include "Math/MyMath.h"

namespace EwanEngine {

    /// <summary>
    /// 3D空間上にデバッグ用の線分（Line）、AABB（立方体）、球体（Sphere）などを即時描画するための動的描画管理クラス。
    /// 毎フレーム書き換え可能な頂点バッファを保持し、全ブレンドモード分のパイプラインを事前に生成して切り替えます。
    /// シングルトンパターンを適用しています。
    /// </summary>
    class PrimitiveDrawer {

    public:
        // --- 定数と型 ---
        /// <summary>1フレーム内に描画可能な最大線分本数（頂点バッファの確保サイズに影響）</summary>
        static const UINT kMaxLineCount = 32768;
        /// <summary>1つの線分を構成する頂点数（始点・終点の2頂点固定）</summary>
        static const UINT kVertexCountLine = 2;

        /// <summary>
        /// 描画頂点構造体。
        /// </summary>
        struct VertexPosColor {
            MyMath::Vector3 pos;   /// <summary>3D座標位置</summary>
            MyMath::Vector4 color; /// <summary>頂点カラー (RGBA)</summary>
        };

        /// <summary>
        /// ブレンドモードごとにペアリングされるパイプライン状態オブジェクト。
        /// </summary>
        struct PipelineSet {
            Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature; /// <summary>ルートシグネチャ</summary>
            Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState; /// <summary>パイプラインステートオブジェクト</summary>
        };

        /// <summary>
        /// 線分描画用の動的メッシュバッファ情報。
        /// </summary>
        struct Mesh {
            PerFrameBuffer vertices;                           /// <summary>頂点バッファ（フレームごとの複製）</summary>
            D3D12_VERTEX_BUFFER_VIEW vbView{};               /// <summary>頂点バッファビュー</summary>
        };

        /// <summary>
        /// 頂点シェーダーに転送する座標変換行列。
        /// </summary>
        struct TransformationMatrix {
            MyMath::Matrix4x4 WVP; /// <summary>ビュー・プロジェクション合成行列</summary>
        };

        // --- 初期化・終了 ---
        /// <summary>
        /// シングルトンインスタンスを取得します。
        /// </summary>
        /// <returns>PrimitiveDrawerのユニークなインスタンスポインタ</returns>
        static PrimitiveDrawer* GetInstance();

        /// <summary>
        /// 初期化処理を行います。頂点バッファ（フレームごとの複製）の確保、WVP の値の用意、全パイプラインの構築を行います。
        /// </summary>
        /// <param name="device">リソースやパイプライン生成に使用するDirectX12デバイス</param>
        void Initialize(ID3D12Device* device);

        /// <summary>
        /// 後始末（解放処理）を行います。生成したすべてのリソースやパイプラインをリセットします。
        /// </summary>
        void Finalize();

        // --- 線を積む ---
        /// <summary>
        /// 1フレームの描画蓄積本数をゼロにリセットします。毎フレーム描画処理の先頭等で呼び出します。
        /// </summary>
        void Reset();

        /// <summary>
        /// 3D空間上の任意の始点から終点へ向けてカラー線分を登録します。
        /// </summary>
        /// <param name="p1">始点の3D座標</param>
        /// <param name="p2">終点の3D座標</param>
        /// <param name="color">線分のRGBAカラー</param>
        void DrawLine3d(const MyMath::Vector3& p1, const MyMath::Vector3& p2, const MyMath::Vector4& color);

        /// <summary>
        /// 物に隠れても見える線（深度を見ない）。普通の線のあとに描く。中に埋まった当たり判定の形・面と重なる線を見せるため
        /// </summary>
        /// <remarks>普通の線と同じバッファの後ろから詰める（合わせて kMaxLineCount 本まで）</remarks>
        void DrawLine3dOnTop(const MyMath::Vector3& p1, const MyMath::Vector3& p2, const MyMath::Vector4& color);

        /// <summary>
        /// 3D空間上に軸平行境界ボックス (AABB) をワイヤーフレームで描画登録します。
        /// </summary>
        /// <param name="aabb">描画対象のAABB構造体</param>
        /// <param name="color">ワイヤーフレームのRGBAカラー</param>
        void DrawAABB(const MyMath::AABB& aabb, const MyMath::Vector4& color);

        /// <summary>
        /// 3D空間上に球体 (Sphere) をワイヤーフレーム（3軸の円の組み合わせ）で描画登録します。
        /// </summary>
        /// <param name="center">球体の中心座標</param>
        /// <param name="radius">球体の半径</param>
        /// <param name="color">円のRGBAカラー</param>
        void DrawSphere(const MyMath::Vector3& center, float radius, const MyMath::Vector4& color);

        // --- 描画 ---
        /// <summary>
        /// 蓄積された線分データを確定させ、GPUコマンドリストを積んで一括描画を実行します。
        /// </summary>
        void ExecuteDraw();

        /// <summary>
        /// 描画の座標変換に使用するカメラのビュー・プロジェクション行列を参照設定します。
        /// </summary>
        /// <param name="camera">適用するカメラオブジェクトのポインタ</param>
        void SetCamera(const Camera* camera) { camera_ = camera; }

        /// <summary>
        /// カメラの物を介さずに、ビュー×射影の行列で描きます（ECS の RenderSystem が使う）。`SetCamera` より優先。
        /// </summary>
        /// <remarks>`ExecuteDraw` のあとで忘れます（描いていないフレームに古いカメラで描かないため）</remarks>
        void SetViewProjection(const MyMath::Matrix4x4& viewProjection) { viewProjection_ = viewProjection; hasViewProjection_ = true; }

        /// <summary>
        /// 線分描画のブレンドモードを設定します。
        /// </summary>
        /// <param name="blendMode">適用するBlendMode（kNormal、kAddなど）</param>
        void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

    private:
        PrimitiveDrawer() = default;
        ~PrimitiveDrawer() = default;
        PrimitiveDrawer(const PrimitiveDrawer&) = delete;
        PrimitiveDrawer& operator=(const PrimitiveDrawer&) = delete;

        // --- 内部の道具 ---
        /// <summary>
        /// アップロードヒープ上にバッファリソースを作成します（内部ユーティリティ）。
        /// </summary>
        Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(ID3D12Device* device, size_t sizeInBytes);

        /// <summary>
        /// 指定されたブレンドモードに応じたグラフィックスパイプラインを構築します（内部ユーティリティ）。
        /// </summary>
        std::unique_ptr<PipelineSet> CreateGraphicsPipeline(ID3D12Device* device, EwanEngine::BlendMode blendMode, bool depthTest = true);

    private:
        ID3D12Device* device_ = nullptr;
        std::unique_ptr<Mesh> lineMesh_;
        uint32_t indexLine_ = 0;
        /// <summary>隠れても見える線の本数（バッファの後ろから詰める）</summary>
        uint32_t onTopLines_ = 0;
        const Camera* camera_ = nullptr;
        MyMath::Matrix4x4 viewProjection_{};
        bool hasViewProjection_ = false;
        BlendMode blendMode_ = BlendMode::kNormal;

        FrameConstant<TransformationMatrix> wvpConstant_;
        TransformationMatrix* wvpData_ = nullptr;

        // 全ブレンドモードに対応するパイプライン配列
        std::array<std::unique_ptr<PipelineSet>, static_cast<size_t>(BlendMode::kCount)> pipelineSets_;
        /// <summary>隠れても見える線（半透明・深度を見ない）</summary>
        std::unique_ptr<PipelineSet> onTopPipeline_;
    };
}