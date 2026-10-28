#include "Base/GpuCheck.h"
#include "DirectionalLight.h"
#include <cassert>

namespace EwanEngine {
	void DirectionalLight::Initialize(ID3D12Device* device) {
		// リソース用のヒープ設定
		// 専用の定数バッファは持たない。値は CPU 側に置き、描くときにそのフレームのリングへ写す（FrameConstant）
		(void)device;
		data = constant_.Data();

		// 初期値の設定
		data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		data->direction = { 0.0f, -1.0f, 0.0f };
		data->intensity = 1.0f;
	}

	void DirectionalLight::Update() {
		// 現在は特に行う更新処理はありません
	}
}