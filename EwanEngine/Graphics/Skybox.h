#pragma once
#include "Math/MyMath.h"
#include <d3d12.h>
#include <wrl.h>
#include <string>
#include <cstdint>

namespace EwanEngine {
    class Camera;

    class Skybox {
    public:
        void Initialize(const std::string& filePath);
        void Draw(const Camera& camera);

    private:
        struct SkyboxVertex {
            MyMath::Vector4 position;
        };

        struct TransformationMatrix {
            MyMath::Matrix4x4 WVP;
        };

        void CreateMesh();

        Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
        D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

        Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
        D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

        Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource_;
        TransformationMatrix* wvpData_ = nullptr;

        uint32_t textureHandle_ = 0;
    };
}