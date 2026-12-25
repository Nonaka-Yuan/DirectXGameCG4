#include "Skybox.h"

#include <array>
#include <cassert>
#include <cstring>

#include "Base/GraphicsDevice.h"
#include "Graphics/TextureManager.h"
#include "Graphics/GraphicsPipeline.h"
#include "3D/Camera.h"

using namespace MyMath;

namespace EwanEngine {

    //=============================================================================
    // 初期化
    //=============================================================================


    // ===== 内側を向いた立方体を作る =====
    void Skybox::CreateMesh() {
        auto* graphicsDevice = GraphicsDevice::GetInstance();

        // --- 頂点（面ごとに4つ） ---
        std::array<SkyboxVertex, 24> vertexData{};
        // 右面 [0,1,2][2,1,3] 内側を向く
        vertexData[0].position = { 1.0f, 1.0f, 1.0f, 1.0f };
        vertexData[1].position = { 1.0f, 1.0f, -1.0f, 1.0f };
        vertexData[2].position = { 1.0f, -1.0f, 1.0f, 1.0f };
        vertexData[3].position = { 1.0f, -1.0f, -1.0f, 1.0f };
        // 左面
        vertexData[4].position = { -1.0f, 1.0f, -1.0f, 1.0f };
        vertexData[5].position = { -1.0f, 1.0f, 1.0f, 1.0f };
        vertexData[6].position = { -1.0f, -1.0f, -1.0f, 1.0f };
        vertexData[7].position = { -1.0f, -1.0f, 1.0f, 1.0f };
        // 前面
        vertexData[8].position = { -1.0f, 1.0f, 1.0f, 1.0f };
        vertexData[9].position = { 1.0f, 1.0f, 1.0f, 1.0f };
        vertexData[10].position = { -1.0f, -1.0f, 1.0f, 1.0f };
        vertexData[11].position = { 1.0f, -1.0f, 1.0f, 1.0f };
        // 後面
        vertexData[12].position = { 1.0f, 1.0f, -1.0f, 1.0f };
        vertexData[13].position = { -1.0f, 1.0f, -1.0f, 1.0f };
        vertexData[14].position = { 1.0f, -1.0f, -1.0f, 1.0f };
        vertexData[15].position = { -1.0f, -1.0f, -1.0f, 1.0f };
        // 上面
        vertexData[16].position = { -1.0f, 1.0f, -1.0f, 1.0f };
        vertexData[17].position = { 1.0f, 1.0f, -1.0f, 1.0f };
        vertexData[18].position = { -1.0f, 1.0f, 1.0f, 1.0f };
        vertexData[19].position = { 1.0f, 1.0f, 1.0f, 1.0f };
        // 下面
        vertexData[20].position = { -1.0f, -1.0f, 1.0f, 1.0f };
        vertexData[21].position = { 1.0f, -1.0f, 1.0f, 1.0f };
        vertexData[22].position = { -1.0f, -1.0f, -1.0f, 1.0f };
        vertexData[23].position = { 1.0f, -1.0f, -1.0f, 1.0f };

        // --- 頂点の番号（面ごとに三角形2枚） ---
        std::array<uint32_t, 36> indexData{};
        for (uint32_t face = 0; face < 6; ++face) {
            uint32_t base = face * 4;
            uint32_t idx = face * 6;
            indexData[idx + 0] = base + 0;
            indexData[idx + 1] = base + 1;
            indexData[idx + 2] = base + 2;
            indexData[idx + 3] = base + 2;
            indexData[idx + 4] = base + 1;
            indexData[idx + 5] = base + 3;
        }

        // --- GPU のバッファへ写す ---
        vertexResource_ = graphicsDevice->CreateBufferResource(sizeof(vertexData));
        SkyboxVertex* mappedVertex = nullptr;
        vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedVertex));
        std::memcpy(mappedVertex, vertexData.data(), sizeof(vertexData));
        vertexResource_->Unmap(0, nullptr);

        vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
        vertexBufferView_.SizeInBytes = sizeof(vertexData);
        vertexBufferView_.StrideInBytes = sizeof(SkyboxVertex);

        indexResource_ = graphicsDevice->CreateBufferResource(sizeof(indexData));
        uint32_t* mappedIndex = nullptr;
        indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedIndex));
        std::memcpy(mappedIndex, indexData.data(), sizeof(indexData));
        indexResource_->Unmap(0, nullptr);

        indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
        indexBufferView_.SizeInBytes = sizeof(indexData);
        indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

        // 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
        wvpData_ = wvpConstant_.Data();
    }

    // ===== 立方体とテクスチャを用意する =====
    void Skybox::Initialize(const std::string& filePath) {
        CreateMesh();
        textureHandle_ = TextureManager::GetInstance()->Load(filePath);
    }

    //=============================================================================
    // 描画
    //=============================================================================


    // ===== カメラの向きだけで立方体を描く =====
    void Skybox::Draw(const Camera& camera) {
        auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

        // --- 行列（平行移動を消して、カメラがどこにいても空が無限に遠く見えるように） ---
        Matrix4x4 viewNoTranslation = camera.matView;
        viewNoTranslation.m[3][0] = 0.0f;
        viewNoTranslation.m[3][1] = 0.0f;
        viewNoTranslation.m[3][2] = 0.0f;

        wvpData_->WVP = Multiply(viewNoTranslation, camera.matProjection);

        // --- 描く ---
        commandList->SetGraphicsRootSignature(GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kSkybox));
        commandList->SetPipelineState(GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kSkybox));

        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
        commandList->IASetIndexBuffer(&indexBufferView_);

        commandList->SetGraphicsRootConstantBufferView(0, wvpConstant_.GpuAddress());
        commandList->SetGraphicsRootDescriptorTable(1, TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle_)); // ★既存の仕組みをそのまま使う

        commandList->DrawIndexedInstanced(36, 1, 0, 0, 0);
    }

}