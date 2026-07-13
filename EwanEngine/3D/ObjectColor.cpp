#include "ObjectColor.h"
#include "Base/DirectXCommon.h"

namespace EwanEngine {
	// クラスの初期化処理
	void ObjectColor::Initialize() {
		CreateConstBuffer();
		color_ = { 1.0f, 1.0f, 1.0f, 1.0f }; // 初期色は白（元のテクスチャの色）
		TransferData();
	}

	// 色情報用の定数バッファを生成する
	void ObjectColor::CreateConstBuffer() {
		auto device = DirectXCommon::GetInstance()->GetDevice();

		D3D12_HEAP_PROPERTIES heapProps{};
		heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		// 定数バッファは256バイトアラインメントが必要なためサイズを調整
		resourceDesc.Width = (sizeof(MyMath::Vector4) + 0xff) & ~0xff;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		device->CreateCommittedResource(
			&heapProps, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
			IID_PPV_ARGS(&constBuffer_)
		);

		// 常にマッピングしておく
		constBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constMap_));
	}

	// 設定されている色データを定数バッファに転送（コピー）する
	void ObjectColor::TransferData() {
		*constMap_ = color_;
	}
}