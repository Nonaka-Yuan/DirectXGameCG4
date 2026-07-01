#pragma once
#pragma once
#include "EwanEngine/Math/MyMath.h"
#include <d3d12.h>
#include <wrl.h>

namespace EwanEngine {
	class ObjectColor {
	public:
		// 初期化
		void Initialize();

		// 色のセットとゲット
		void SetColor(const MyMath::Vector4& color) {
			color_ = color;
			TransferMatrix(); // 値を変えたら即座にGPUへ転送
		}
		const MyMath::Vector4& GetColor() const { return color_; }

		// 定数バッファの取得（Modelクラスで使います）
		ID3D12Resource* GetConstBuffer() const { return constBuffer_.Get(); }

	private:
		// 定数バッファ
		Microsoft::WRL::ComPtr<ID3D12Resource> constBuffer_;
		// マッピング済みアドレス
		MyMath::Vector4* constMap_ = nullptr;
		// 色データ (初期値は真っ白)
		MyMath::Vector4 color_ = { 1.0f, 1.0f, 1.0f, 1.0f };

		// バッファ生成と転送
		void CreateConstBuffer();
		void TransferMatrix();
	};
}

