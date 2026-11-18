#include "WorldTransform.h"

#include <cassert>

namespace EwanEngine {
	//=============================================================================
	// 初期化
	//=============================================================================


	// ===== 単位行列にして写す =====
	void WorldTransform::Initialize() {
		// 専用の定数バッファは持たない。GPU へはフレームごとのリングに写す（FrameConstant）
		matWorld_ = MyMath::MakeIdentity4x4();
		TransferMatrix(matWorld_);
	}

	//=============================================================================
	// 行列の計算・GPU へ写す
	//=============================================================================


	// ===== 拡大・回転・位置と親からワールド行列を作る =====
	void WorldTransform::UpdateMatrix() {
		matWorld_ = MyMath::MakeAffineMatrix(scale_, rotation_, translation_);

		// 行ベクトルの決まり（v * M）なので、自分の行列の右に親の行列を掛ける
		if (parent_) {
			matWorld_ = MyMath::Multiply(matWorld_, parent_->matWorld_);
		}
	}

	// ===== 自分の行列を写す =====
	void WorldTransform::TransferMatrix() {
		TransferMatrix(matWorld_);
	}

	// ===== 渡された行列を写す =====
	void WorldTransform::TransferMatrix(const MyMath::Matrix4x4& overrideWorldMatrix) {
		ConstBufferDataWorldTransform& data = constant_.Value();
		data.matWorld = overrideWorldMatrix;
		// 法線は逆転置行列で変換する（拡大が軸ごとに違っても面に垂直なままにするため）
		data.matWorldInverseTranspose = MyMath::Transpose(MyMath::Inverse(overrideWorldMatrix));
	}
}