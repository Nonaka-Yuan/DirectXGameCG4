#pragma once
#include <d3d12.h>
#include <wrl.h>

#include "Math/MyMath.h"
#include "Graphics/FrameConstant.h"

namespace EwanEngine {
	/// <summary>
	/// オブジェクトの色情報を管理・GPUへ転送するクラス。
	/// 3Dモデルなどの描画時に、元のテクスチャに対して乗算する色（Color）を制御します。
	/// 専用の定数バッファは持たず、色を変えたらフレームごとのリング（FrameConstant）へ写します。
	/// </summary>
	/// <remarks>
	/// 色はインスタンスごとに持つため、オブジェクトごとにインスタンスを生成して使用してください。
	/// </remarks>
	class ObjectColor {
	public:
		/// <summary>
		/// クラスの初期化処理を行います。
		/// </summary>
		/// <remarks>
		/// 初期色（白）の設定と、初回データ転送を行います。
		/// </remarks>
		void Initialize();

		/// <summary>
		/// 色（RGBA）を設定し、自動でGPUへ転送します。
		/// </summary>
		/// <param name="color">設定する色 (各成分 0.0f ～ 1.0f)</param>
		void SetColor(const MyMath::Vector4& color) {
			color_ = color;
			TransferData(); // 値を変えたら即座にGPUへ転送
		}

		/// <summary>
		/// 現在設定されている色を取得します。
		/// </summary>
		/// <returns>現在の色データ（MyMath::Vector4）への常時参照</returns>
		const MyMath::Vector4& GetColor() const { return color_; }

		/// <summary>GPU の番地（このフレームのリングに写した先）</summary>
		D3D12_GPU_VIRTUAL_ADDRESS GetGpuAddress() const { return constant_.GpuAddress(); }

	private:
		// GPU へ送る値（フレームごとのリングに写す）
		FrameConstant<MyMath::Vector4> constant_;
		// 色データ (初期値は真っ白)
		MyMath::Vector4 color_ = { 1.0f, 1.0f, 1.0f, 1.0f };


		/// <summary>
		/// 設定されている色データを定数バッファに転送（コピー）します。
		/// </summary>
		void TransferData();
	};
}