#include "ObjectColor.h"

namespace EwanEngine {
	//=============================================================================
	// 初期化・GPU へ写す
	//=============================================================================


	// ===== 白にして写す =====
	void ObjectColor::Initialize() {
		// 専用の定数バッファは持たない。GPU へはフレームごとのリングに写す（FrameConstant）
		color_ = { 1.0f, 1.0f, 1.0f, 1.0f }; // 初期色は白（元のテクスチャの色）
		TransferData();
	}

	// ===== 色をこのフレームの定数に写す =====
	void ObjectColor::TransferData() {
		constant_.Value() = color_;
	}
}