#pragma once
#include <d3d12.h>
#include <wrl.h>
#include  "EwanEngine\Math\MyMath.h"

namespace EwanEngine {
	class DirectionalLight {
	public:
		// シェーダー側に送る構造体
		struct ConstBufferData {
			MyMath::Vector4 color;     // ライトの色
			MyMath::Vector3 direction; // ライトの向き
			float intensity;           // 輝度
		};

		// 初期化
		void Initialize(ID3D12Device* device);

		// 更新（ImGuiなどで値を書き換えた後に呼ぶ）
		void Update();

		// getter
		D3D12_GPU_VIRTUAL_ADDRESS GetGPUVirtualAddress() const {
			return constantBuffer->GetGPUVirtualAddress();
		}

		// 操作用のパブリック変数（ImGuiから直接いじれるようにします）
		ConstBufferData* data = nullptr;

	private:
		Microsoft::WRL::ComPtr<ID3D12Resource> constantBuffer;
	};
}