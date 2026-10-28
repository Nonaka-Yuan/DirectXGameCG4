#include "Base/GpuCheck.h"
#include "SpotLight.h"
#include <cassert>
#include <cmath>
#include <numbers>

namespace EwanEngine {
	// クラスの初期化処理
	void SpotLight::Initialize(ID3D12Device* device) {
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
		data->position = { 0.0f, 5.0f, 0.0f };
		data->intensity = 1.0f;
		data->direction = { 0.0f, -1.0f, 0.0f }; // 真下を向く
		data->distance = 20.0f;
		data->decay = 2.0f;

		// 角度の初期値（シェーダー側での計算負荷削減のため、コサイン値に変換して渡す）
		data->cosAngle = std::cos(std::numbers::pi_v<float> / 6.0f); // 30度
		data->cosFalloffStart = std::cos(std::numbers::pi_v<float> / 9.0f); // 20度
		data->active = 1; // デフォルトで有効
	}

	// ライトの状態を更新
	void SpotLight::Update() {
		// 必要に応じて処理を追加
	}
}