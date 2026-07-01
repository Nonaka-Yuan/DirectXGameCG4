#pragma once
#include <d3d12.h>
#include <wrl.h>
#include "EwanEngine\Math\MyMath.h"

namespace EwanEngine {
	class PointLight {
	public:
		// シェーダー側に送る構造体 (16バイトアライメントを意識)
		struct ConstBufferData {
			MyMath::Vector4 color;     // ライトの色 (16byte)
			MyMath::Vector3 position;  // ライトの位置 (12byte)
			float intensity;           // 輝度 (4byte)
			float radius;              // ライトの届く最大距離 (4byte)
			float decay;               // 減衰率 (4byte)
			float padding[2];          // パディング (8byte)
		};

		void Initialize(ID3D12Device* device);
		void Update();

		D3D12_GPU_VIRTUAL_ADDRESS GetGPUVirtualAddress() const {
			return constantBuffer->GetGPUVirtualAddress();
		}

		ConstBufferData* data = nullptr;

	private:
		Microsoft::WRL::ComPtr<ID3D12Resource> constantBuffer;
	};
}