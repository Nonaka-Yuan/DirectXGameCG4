#pragma once
#include <type_traits> 

#include <d3d12.h>
#include <wrl.h>

#include "Math/MyMath.h"
#include "Graphics/FrameConstant.h"

namespace EwanEngine {
	//=============================================================================
	// GPU へ送るワールド行列
	//=============================================================================


	/// <summary>
	/// 定数バッファ用のワールド変換データ構造体。
	/// 頂点シェーダーに送る行列データを格納します。
	/// </summary>
	struct ConstBufferDataWorldTransform {
		MyMath::Matrix4x4 matWorld;                  /// <summary>ローカル座標からワールド座標への変換行列</summary>
		MyMath::Matrix4x4 matWorldInverseTranspose;  /// <summary>法線ベクトルの正確な変換に用いる、ワールド行列の逆転置行列</summary>
	};

	//=============================================================================
	// ワールド変換
	//=============================================================================


	/// <summary>
	/// 3Dオブジェクトのトランスフォーム（位置・回転・拡大縮小）を管理するクラス。
	/// 親トランスフォームを指定することで、ゲーム内での階層構造（親子関係）を表現できます。
	/// </summary>
	class WorldTransform {
	public:
		/// <summary>ローカル座標系での拡大縮小倍率 (XYZ)</summary>
		MyMath::Vector3 scale_ = { 1.0f, 1.0f, 1.0f };
		/// <summary>X, Y, Z軸回りのローカル回転角 (ラジアン)</summary>
		MyMath::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };
		/// <summary>ローカル座標系での位置</summary>
		MyMath::Vector3 translation_ = { 0.0f, 0.0f, 0.0f };
		/// <summary>最終的に計算されたローカル → ワールド変換行列</summary>
		MyMath::Matrix4x4 matWorld_;
		/// <summary>親となるワールドトランスフォームへのポインタ（NULLの場合は親なし）</summary>
		const WorldTransform* parent_ = nullptr;

		WorldTransform() = default;
		~WorldTransform() = default;

		/// <summary>
		/// 初期化処理を行います。単位行列での初期化と転送を自動で実行します（専用の定数バッファは持ちません）。
		/// </summary>
		void Initialize();

		/// <summary>
		/// 現在の scale_, rotation_, translation_ からアフィン変換行列を再計算します。
		/// parent_ が設定されている場合は、自動的に親のワールド行列を乗算して階層構造を適用します。
		/// </summary>
		void UpdateMatrix();

		/// <summary>
		/// 現在自身が保持している matWorld_ を定数バッファを通じてGPU側へ転送します。
		/// 法線変換用の逆転置行列も内部で自動計算して同時に転送されます。
		/// </summary>
		void TransferMatrix();

		/// <summary>
		/// 外部から直接指定された行列を定数バッファへ転送します（上書き版）。
		/// アニメーションシステムや物理演算の結果などをそのまま流し込みたい場合に使用します。
		/// </summary>
		/// <param name="overrideWorldMatrix">転送して上書きしたい4x4行列</param>
		void TransferMatrix(const MyMath::Matrix4x4& overrideWorldMatrix);

		/// <summary>GPU の番地（このフレームのリングに写した先）。描く直前に聞いてください</summary>
		D3D12_GPU_VIRTUAL_ADDRESS GetGpuAddress() const { return constant_.GpuAddress(); }

	private:
		// GPU へ送る値。フレームごとのリングに写す（物ごとの専用バッファは持たない）
		FrameConstant<ConstBufferDataWorldTransform> constant_;

		// コピー禁止仕様
		WorldTransform(const WorldTransform&) = delete;
		WorldTransform& operator=(const WorldTransform&) = delete;
	};

	// クラスがコピー代入可能でないことをコンパイル時に保証
	static_assert(!std::is_copy_assignable_v<WorldTransform>);
}