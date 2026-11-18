#include "PointLight.h"

#include <cassert>

#include "Base/GpuCheck.h"

namespace EwanEngine {
	//=============================================================================
	// 初期化・更新
	//=============================================================================


	// ===== 既定の点光源にする =====
	// クラスの初期化処理
	void PointLight::Initialize(ID3D12Device* device) {
		// 専用の定数バッファは持たない。値は CPU 側に置き、描くときにそのフレームのリングへ写す（FrameConstant）
		(void)device;
		data = constant_.Data();

		// ライトの初期設定
		data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		data->position = { 0.0f, 0.0f, 0.0f };
		data->intensity = 1.0f;
		data->radius = 10.0f; // デフォルトの到達距離
		data->decay = 1.0f;   // デフォルトの減衰率
	}

	// ===== 更新（今は何もしない） =====
	// ライトの状態を更新
	void PointLight::Update() {
		// 必要に応じて処理を追加
	}
}