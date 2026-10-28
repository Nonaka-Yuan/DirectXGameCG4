#include "WorldTransform.h"
#include <cassert>

namespace EwanEngine {
	void WorldTransform::Initialize() {
		// 専用の定数バッファは持たない。GPU へはフレームごとのリングに写す（FrameConstant）
		matWorld_ = MyMath::MakeIdentity4x4();
		TransferMatrix(matWorld_);
	}

	void WorldTransform::UpdateMatrix() {
		matWorld_ = MyMath::MakeAffineMatrix(scale_, rotation_, translation_);

		if (parent_) {
			matWorld_ = MyMath::Multiply(matWorld_, parent_->matWorld_);
		}
	}

	void WorldTransform::TransferMatrix() {
		TransferMatrix(matWorld_);
	}

	void WorldTransform::TransferMatrix(const MyMath::Matrix4x4& overrideWorldMatrix) {
		ConstBufferDataWorldTransform& data = constant_.Value();
		data.matWorld = overrideWorldMatrix;
		data.matWorldInverseTranspose = MyMath::Transpose(MyMath::Inverse(overrideWorldMatrix));
	}
}