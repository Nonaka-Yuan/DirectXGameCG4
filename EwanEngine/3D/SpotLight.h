#pragma once
#include <d3d12.h>
#include <wrl.h>
#include "EwanEngine\Math\MyMath.h"

namespace EwanEngine {
	class SpotLight {
	public:
		struct ConstBufferData {
			MyMath::Vector4 color;           // ライトの色 (16byte)
			MyMath::Vector3 position;        // ライトの位置 (12byte)
			float intensity;                 // 輝度 (4byte)
			MyMath::Vector3 direction;       // ライトの向き (12byte)
			float distance;                  // ライトの届く最大距離 (4byte)
			float decay;                     // 減衰率 (4byte)
			float cosAngle;                  // スポットライトの余弦（外側の角度）(4byte)
			float cosFalloffStart;           // スポットライトの余弦（内側の減衰開始角度）(4byte)
			int active;                      // 有効フラグ (4byte)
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