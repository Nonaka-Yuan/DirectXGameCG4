#include "SpotLight.h"

#include <cassert>
#include <cmath>
#include <numbers>

#include "Base/GpuCheck.h"

namespace EwanEngine {
	//=============================================================================
	// 初期化・更新
	//=============================================================================


	// ===== 既定のスポットライトにする =====
	// クラスの初期化処理
	void SpotLight::Initialize(ID3D12Device* device) {
		// 専用の定数バッファは持たない。値は CPU 側に置き、描くときにそのフレームのリングへ写す（FrameConstant）
		(void)device;
		data = constant_.Data();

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

	// ===== 更新（今は何もしない） =====
	// ライトの状態を更新
	void SpotLight::Update() {
		// 必要に応じて処理を追加
	}
}