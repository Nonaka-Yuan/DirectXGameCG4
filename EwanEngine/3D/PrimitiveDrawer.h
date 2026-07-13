#pragma once
#include "Graphics/GraphicsPipeline.h"
#include "3D/Camera.h"
#include "Math/MyMath.h"
#include <d3d12.h>
#include <wrl.h>
#include <array>
#include <memory>
#include <string>
#include <cstdint>

namespace EwanEngine {

    class PrimitiveDrawer {

    public:
        static const UINT kMaxLineCount = 32768;
        static const UINT kVertexCountLine = 2;


        struct VertexPosColor {
            MyMath::Vector3 pos;
            MyMath::Vector4 color;
        };

        struct PipelineSet {
            Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;
            Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState;
        };

        struct Mesh {
            Microsoft::WRL::ComPtr<ID3D12Resource> vertBuff;
            D3D12_VERTEX_BUFFER_VIEW vbView{};
            VertexPosColor* vertMap = nullptr;
        };

        struct TransformationMatrix {
            MyMath::Matrix4x4 WVP;
        };

        static PrimitiveDrawer* GetInstance();

        void Initialize(ID3D12Device* device);
        void Finalize();
        void Reset();
        void DrawLine3d(const MyMath::Vector3& p1, const MyMath::Vector3& p2, const MyMath::Vector4& color);
        void DrawAABB(const MyMath::AABB& aabb, const MyMath::Vector4& color);
        void DrawSphere(const MyMath::Vector3& center, float radius, const MyMath::Vector4& color);
        void ExecuteDraw();

        // setter
        void SetCamera(const Camera* camera) { camera_ = camera; }
        void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

    private:
        PrimitiveDrawer() = default;
        ~PrimitiveDrawer() = default;
        PrimitiveDrawer(const PrimitiveDrawer&) = delete;
        PrimitiveDrawer& operator=(const PrimitiveDrawer&) = delete;

        Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(ID3D12Device* device, size_t sizeInBytes);

        std::unique_ptr<PipelineSet> CreateGraphicsPipeline(ID3D12Device* device, EwanEngine::BlendMode blendMode);

    private:
        ID3D12Device* device_ = nullptr;
        std::unique_ptr<Mesh> lineMesh_;
        uint32_t indexLine_ = 0;
        const Camera* camera_ = nullptr;
        BlendMode blendMode_ = BlendMode::kNormal;

        Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource_;
        TransformationMatrix* wvpData_ = nullptr;

        std::array<std::unique_ptr<PipelineSet>, static_cast<size_t>(BlendMode::kCount)> pipelineSets_;
    };
}