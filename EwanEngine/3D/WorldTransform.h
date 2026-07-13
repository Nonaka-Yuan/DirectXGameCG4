#pragma once
#include "Math/MyMath.h"
#include <d3d12.h>
#include <wrl.h>
#include <type_traits> 

namespace EwanEngine {
	// 定数バッファ用データ構造体
	struct ConstBufferDataWorldTransform {
		MyMath::Matrix4x4 matWorld; // ローカル → ワールド変換行列
		MyMath::Matrix4x4 matWorldInverseTranspose;
	};

	class WorldTransform {
	public:
		// ローカルスケール
		MyMath::Vector3 scale_ = { 1.0f, 1.0f, 1.0f };
		// X,Y,Z軸回りのローカル回転角
		MyMath::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };
		// ローカル座標
		MyMath::Vector3 translation_ = { 0.0f, 0.0f, 0.0f };
		// ローカル → ワールド変換行列
		MyMath::Matrix4x4 matWorld_;
		// 親となるワールド変換へのポインタ
		const WorldTransform* parent_ = nullptr;

		WorldTransform() = default;
		~WorldTransform() = default;

		// 初期化
		void Initialize();
		// 定数バッファ生成
		void CreateConstBuffer();
		// マッピングする
		void Map();
		// 行列を計算する（親との階層計算も含む）
		void UpdateMatrix();
		// 行列を転送する
		void TransferMatrix();
		// 行列を転送する（上書き版：アニメーションなど外部から計算した行列を使う）
		void TransferMatrix(const MyMath::Matrix4x4& overrideWorldMatrix);

		// 定数バッファの取得
		const Microsoft::WRL::ComPtr<ID3D12Resource>& GetConstBuffer() const { return constBuffer_; }

	private:
		// 定数バッファ
		Microsoft::WRL::ComPtr<ID3D12Resource> constBuffer_;
		// マッピング済みアドレス
		ConstBufferDataWorldTransform* constMap_ = nullptr;

		// コピー禁止
		WorldTransform(const WorldTransform&) = delete;
		WorldTransform& operator=(const WorldTransform&) = delete;
	};

	// クラスがコピー代入可能でないことを保証する（コンパイル時チェック）
	static_assert(!std::is_copy_assignable_v<WorldTransform>);
}