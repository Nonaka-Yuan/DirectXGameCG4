#include "ObjectColor.h"

namespace EwanEngine {
	void ObjectColor::Initialize() {
		// 専用の定数バッファは持たない。GPU へはフレームごとのリングに写す（FrameConstant）
		color_ = { 1.0f, 1.0f, 1.0f, 1.0f }; // 初期色は白（元のテクスチャの色）
		TransferData();
	}

	void ObjectColor::TransferData() {
		constant_.Value() = color_;
	}
}