#include "PrimitiveDrawer.h"

#include <numbers>
#include <cassert>
#include <cmath>

#include "Base/GpuCheck.h"
#include "base/DirectXCommon.h"
#include "Graphics/ShaderCompiler.h"
#include "Base/AssetPath.h"
#include "Math/MyMath.h"

namespace EwanEngine {

    //=============================================================================
    // 初期化・終了
    //=============================================================================


    // ===== ただ1つの置き場所を返す =====
    // シングルトンインスタンスの取得
    PrimitiveDrawer* PrimitiveDrawer::GetInstance() {
        static PrimitiveDrawer instance;
        return &instance;
    }

    // ===== 線の入れ物とパイプラインを用意する =====
    // 各リソースの初期化とパイプラインの事前構築
    void PrimitiveDrawer::Initialize(ID3D12Device* device) {
        assert(device);
        device_ = device;

        // --- 1. 頂点バッファの生成（最大線分本数分を確保） ---
        lineMesh_ = std::make_unique<Mesh>();
        size_t sizeVB = sizeof(VertexPosColor) * kMaxLineCount * kVertexCountLine;
        // 線は毎フレーム書き直すので、フレームの数だけ複製を持つ（GPU が前のフレームの線を読んでいる間に上書きしない）
        lineMesh_->vertices.Create(sizeVB);

        // ビューの設定

        lineMesh_->vbView.SizeInBytes = static_cast<UINT>(sizeVB);
        lineMesh_->vbView.StrideInBytes = sizeof(VertexPosColor);

        // 常時マッピングしておく（毎フレーム高速書き換えを可能にするため）


        // --- 2. WVP用の定数バッファ生成 ---
        // 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
        wvpData_ = wvpConstant_.Data();
        wvpData_->WVP = MyMath::MakeIdentity4x4();

        // --- 3. 全ブレンドモード分のパイプラインを生成 ---
        // 型を size_t で統一し、生成関数に引数として渡す
        for (size_t i = 0; i < static_cast<size_t>(BlendMode::kCount); ++i) {
            pipelineSets_[i] = CreateGraphicsPipeline(device_, static_cast<BlendMode>(i));
        }
        onTopPipeline_ = CreateGraphicsPipeline(device_, BlendMode::kNormal, false);
    }

    // ===== パイプラインと線の入れ物を捨てる =====
    // リソースの破棄と後始末
    void PrimitiveDrawer::Finalize() {
        // パイプラインをすべて解放
        for (auto& pipelineSet : pipelineSets_) {
            if (pipelineSet) {
                pipelineSet->rootSignature.Reset();
                pipelineSet->pipelineState.Reset();
                pipelineSet.reset();
            }
        }
        onTopPipeline_.reset();


        // 頂点バッファ（メッシュ）を解放
        if (lineMesh_) {
            {
                lineMesh_->vertices.Release();
            }
            lineMesh_.reset();
        }
    }

    //=============================================================================
    // 線を積む
    //=============================================================================


    // ===== 積んだ線を空にする =====
    // 毎フレームのカウントリセット
    void PrimitiveDrawer::Reset() {
        indexLine_ = 0;
        onTopLines_ = 0;
    }

    // ===== 線を1本積む =====
    // 3D線分の追加登録
    void PrimitiveDrawer::DrawLine3d(const MyMath::Vector3& p1, const MyMath::Vector3& p2, const MyMath::Vector4& color) {
        // 上限を超えたらバッファオーバーフロー防止のため描画をスキップ
        if (indexLine_ + onTopLines_ >= kMaxLineCount) return;

        // マップされたバッファに直接現在の線分データを書き込む
        uint32_t targetIndex = indexLine_ * kVertexCountLine;
        // 今のフレームの複製に書く
        VertexPosColor* vertices = lineMesh_->vertices.As<VertexPosColor>();
        vertices[targetIndex] = { p1, color };
        vertices[targetIndex + 1] = { p2, color };

        indexLine_++;
    }

    // ===== 隠れても見える線を1本積む =====
    // 隠れても見える線。バッファの後ろから詰める（描くときに1つの続いた範囲になる）
    void PrimitiveDrawer::DrawLine3dOnTop(const MyMath::Vector3& p1, const MyMath::Vector3& p2, const MyMath::Vector4& color) {
        if (indexLine_ + onTopLines_ >= kMaxLineCount) return;
        ++onTopLines_;
        const uint32_t targetIndex = (kMaxLineCount - onTopLines_) * kVertexCountLine;
        VertexPosColor* vertices = lineMesh_->vertices.As<VertexPosColor>();
        vertices[targetIndex] = { p1, color };
        vertices[targetIndex + 1] = { p2, color };
    }

    // ===== 箱を12本の線で積む =====
    // AABB（立方体）を線分の組み合わせとして登録
    void PrimitiveDrawer::DrawAABB(const MyMath::AABB& aabb, const MyMath::Vector4& color) {
        // std::array の中の C 配列を初期化するので、波括弧を二重にする
        std::array<MyMath::Vector3, 8> v = { {
            {aabb.min.x, aabb.min.y, aabb.min.z}, // 0: 手前左下
            {aabb.max.x, aabb.min.y, aabb.min.z}, // 1: 手前右下
            {aabb.min.x, aabb.max.y, aabb.min.z}, // 2: 手前左上
            {aabb.max.x, aabb.max.y, aabb.min.z}, // 3: 手前右上
            {aabb.min.x, aabb.min.y, aabb.max.z}, // 4: 奥左下
            {aabb.max.x, aabb.min.y, aabb.max.z}, // 5: 奥右下
            {aabb.min.x, aabb.max.y, aabb.max.z}, // 6: 奥左上
            {aabb.max.x, aabb.max.y, aabb.max.z}  // 7: 奥右上
        } };

        // 底面
        DrawLine3d(v[0], v[1], color); DrawLine3d(v[1], v[5], color);
        DrawLine3d(v[5], v[4], color); DrawLine3d(v[4], v[0], color);
        // 天面
        DrawLine3d(v[2], v[3], color); DrawLine3d(v[3], v[7], color);
        DrawLine3d(v[7], v[6], color); DrawLine3d(v[6], v[2], color);
        // 柱
        DrawLine3d(v[0], v[2], color); DrawLine3d(v[1], v[3], color);
        DrawLine3d(v[4], v[6], color); DrawLine3d(v[5], v[7], color);
    }

    // ===== 球を3つの円で積む =====
    // 球体を3面の円の組み合わせとして登録
    void PrimitiveDrawer::DrawSphere(const MyMath::Vector3& center, float radius, const MyMath::Vector4& color) {
        const int kSubdivision = 16; // 分割数（滑らかさ）

        for (int i = 0; i < kSubdivision; ++i) {
            float t1 = (2.0f * std::numbers::pi_v<float> *i) / kSubdivision;
            float t2 = (2.0f * std::numbers::pi_v<float> *(i + 1)) / kSubdivision;

            // XY平面の円
            DrawLine3d({ center.x + radius * std::cos(t1), center.y + radius * std::sin(t1), center.z },
                { center.x + radius * std::cos(t2), center.y + radius * std::sin(t2), center.z }, color);
            // XZ平面の円
            DrawLine3d({ center.x + radius * std::cos(t1), center.y, center.z + radius * std::sin(t1) },
                { center.x + radius * std::cos(t2), center.y, center.z + radius * std::sin(t2) }, color);
            // YZ平面の円
            DrawLine3d({ center.x, center.y + radius * std::cos(t1), center.z + radius * std::sin(t1) },
                { center.x, center.y + radius * std::cos(t2), center.z + radius * std::sin(t2) }, color);
        }
    }

    //=============================================================================
    // 描画
    //=============================================================================


    // ===== 積んだ線をまとめて描く =====
    // 蓄積された頂点コマンドの一括描画命令発行
    void PrimitiveDrawer::ExecuteDraw() {
        const bool useMatrix = hasViewProjection_;
        hasViewProjection_ = false;
        if ((indexLine_ == 0 && onTopLines_ == 0) || (!useMatrix && !camera_)) return;

        auto commandList = EwanEngine::DirectXCommon::GetInstance()->GetCommandList();

        // カメラの行列を取得してWVPバッファを更新
        wvpData_->WVP = useMatrix ? viewProjection_ : MyMath::Multiply(camera_->matView, camera_->matProjection);

        // 現在のブレンドモードのパイプラインを設定
        auto& pipelineSet = pipelineSets_[static_cast<size_t>(blendMode_)];
        commandList->SetPipelineState(pipelineSet->pipelineState.Get());
        commandList->SetGraphicsRootSignature(pipelineSet->rootSignature.Get());

        // トポロジを「ライン」に設定
        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
        lineMesh_->vbView.BufferLocation = lineMesh_->vertices.GpuAddress();
        commandList->IASetVertexBuffers(0, 1, &lineMesh_->vbView);
        commandList->SetGraphicsRootConstantBufferView(0, wvpConstant_.GpuAddress());

        // 描画実行
        if (indexLine_ > 0) { commandList->DrawInstanced(indexLine_ * kVertexCountLine, 1, 0, 0); }

        // 隠れても見える線（後ろから詰めた分）。根の署名は同じ形なので、定数と頂点はそのまま
        if (onTopLines_ > 0) {
            commandList->SetPipelineState(onTopPipeline_->pipelineState.Get());
            commandList->SetGraphicsRootSignature(onTopPipeline_->rootSignature.Get());
            commandList->SetGraphicsRootConstantBufferView(0, wvpConstant_.GpuAddress());
            commandList->DrawInstanced(onTopLines_ * kVertexCountLine, 1, (kMaxLineCount - onTopLines_) * kVertexCountLine, 0);
        }
    }

    //=============================================================================
    // 内部の道具（GPU の物を作る）
    //=============================================================================


    // ===== アップロード用のバッファを作る =====
    // アップロードリソースのヘルパー生成関数
    Microsoft::WRL::ComPtr<ID3D12Resource> PrimitiveDrawer::CreateBufferResource(ID3D12Device* device, size_t sizeInBytes) {
        D3D12_HEAP_PROPERTIES uploadHeapProperties{};
        uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resourceDesc.Width = sizeInBytes;
        resourceDesc.Height = 1;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
        HRESULT hr = device->CreateCommittedResource(
            &uploadHeapProperties,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&resource));
        EW_CHECK_HR(hr);
        return resource;
    }

    // ===== 線を描くパイプラインを作る =====
    // グラフィックスパイプラインおよびルートシグネチャの動的構築
    std::unique_ptr<PrimitiveDrawer::PipelineSet> PrimitiveDrawer::CreateGraphicsPipeline(ID3D12Device* device, BlendMode blendMode, bool depthTest) {
        auto pipelineSet = std::make_unique<PipelineSet>();

        // --- ルートシグネチャ ---
        // RootSignature 作成 (WVPのCBVが1つだけ)
        std::array<D3D12_ROOT_PARAMETER, 1> rootParameters = {};
        rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        rootParameters[0].Descriptor.ShaderRegister = 0;

        D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
        rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        rootSigDesc.pParameters = rootParameters.data();
        rootSigDesc.NumParameters = static_cast<UINT>(rootParameters.size());

        Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;
        HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
        EW_CHECK_HR(hr);
        hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&pipelineSet->rootSignature));
        EW_CHECK_HR(hr);

        // --- 入力レイアウト ---
        // InputLayout (位置情報と頂点カラーの2スロット構成)
        std::array<D3D12_INPUT_ELEMENT_DESC, 2> inputElementDescs = {};
        inputElementDescs[0].SemanticName = "POSITION";
        inputElementDescs[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
        inputElementDescs[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
        inputElementDescs[1].SemanticName = "COLOR";
        inputElementDescs[1].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        inputElementDescs[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

        // --- ブレンド ---
        // BlendState の分岐
        D3D12_BLEND_DESC blendDesc{};
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

        // 引数として渡された blendMode を判定して各ブレンド式を割り当て
        if (blendMode != BlendMode::kNone) {
            blendDesc.RenderTarget[0].BlendEnable = TRUE;
            blendDesc.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
            blendDesc.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
            blendDesc.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
            blendDesc.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
            blendDesc.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;

            switch (blendMode) {
            case BlendMode::kNormal:
                blendDesc.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
                break;
            case BlendMode::kAdd:
                blendDesc.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
                break;
            case BlendMode::kSubtract:
                blendDesc.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
                blendDesc.RenderTarget[0].BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
                break; // 前のコードのフォールスルーバグを防ぐため明示的に追加
            case BlendMode::kMultiply:
                blendDesc.RenderTarget[0].SrcBlend = D3D12_BLEND_DEST_COLOR;
                blendDesc.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
                break;
            case BlendMode::kScreen:
                blendDesc.RenderTarget[0].SrcBlend = D3D12_BLEND_INV_DEST_COLOR;
                blendDesc.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
                break;
            }
        }

        // --- ラスタライザと深度 ---
        D3D12_RASTERIZER_DESC rasterizerDesc{};
        rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE; // 線分描画のため表裏判定（カリング）は行わない
        rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

        D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
        depthStencilDesc.DepthEnable = depthTest ? TRUE : FALSE;
        depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO; // デバッグ線なのでデプスバッファへの書き込みは避ける
        depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

        // --- シェーダとパイプライン ---
        // シェーダーコンパイル（ShaderCompilerを介した読み込み）
        auto vsBlob = EwanEngine::ShaderCompiler::GetInstance()->Compile(EngineAssetW(L"shaders/Primitive.VS.hlsl"), L"vs_6_0");
        auto psBlob = EwanEngine::ShaderCompiler::GetInstance()->Compile(EngineAssetW(L"shaders/Primitive.PS.hlsl"), L"ps_6_0");

        D3D12_GRAPHICS_PIPELINE_STATE_DESC gpsDesc{};
        gpsDesc.pRootSignature = pipelineSet->rootSignature.Get();
        gpsDesc.InputLayout = { inputElementDescs.data(), static_cast<UINT>(inputElementDescs.size()) };
        gpsDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
        gpsDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
        gpsDesc.BlendState = blendDesc;
        gpsDesc.RasterizerState = rasterizerDesc;
        gpsDesc.DepthStencilState = depthStencilDesc;
        gpsDesc.NumRenderTargets = 1;
        // 線はゲームの絵（HDR）へ描く（Application が game->Draw のすぐあとに描く）
        gpsDesc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
        gpsDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        gpsDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE; // トポロジタイプをLINEに指定
        gpsDesc.SampleDesc.Count = 1;
        gpsDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

        hr = device->CreateGraphicsPipelineState(&gpsDesc, IID_PPV_ARGS(&pipelineSet->pipelineState));
        EW_CHECK_HR(hr);

        return pipelineSet;
    }
}