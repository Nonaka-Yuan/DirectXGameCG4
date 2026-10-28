#include "Base/GpuCheck.h"
#include "PointLight.h"
#include <cassert>

namespace EwanEngine {
	// クラスの初期化処理
	void PointLight::Initialize(ID3D12Device* device) {
		D3D12_HEAP_PROPERTIES uploadHeapProperties{};
		uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Width = (sizeof(ConstBufferData) + 0xff) & ~0xff; // 256バイトアライメント
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		HRESULT hr = device->CreateCommittedResource(
			&uploadHeapProperties, D3D12_HEAP_FLAG_NONE,
			&resourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
			IID_PPV_ARGS(&constantBuffer));
		EW_CHECK_HR(hr);

		// 常にマッピングしておく
		constantBuffer->Map(0, nullptr, reinterpret_cast<void**>(&data));

		// ライトの初期設定
		data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		data->position = { 0.0f, 0.0f, 0.0f };
		data->intensity = 1.0f;
		data->radius = 10.0f; // デフォルトの到達距離
		data->decay = 1.0f;   // デフォルトの減衰率
	}

	// ライトの状態を更新
	void PointLight::Update() {
		// 必要に応じて処理を追加
	}
}