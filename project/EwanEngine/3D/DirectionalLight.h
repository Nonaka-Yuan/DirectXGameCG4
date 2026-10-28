#pragma once
#include "Math/MyMath.h"
#include "Graphics/FrameConstant.h"
#include <d3d12.h>
#include <wrl.h>

namespace EwanEngine {
	/// <summary>
	/// 平行光源（ディレクショナルライト）を管理するクラス。
	/// 定数バッファを通じて、色、向き、輝度情報をシェーダーへ送ります。
	/// </summary>
	class DirectionalLight {
	public:
		/// <summary>
		/// シェーダー側の構造体と一致させる定数バッファ用データ構造体。
		/// </summary>
		struct ConstBufferData {
			MyMath::Vector4 color;     // ライトの色
			MyMath::Vector3 direction; // ライトの向き
			float intensity;           // 輝度
		};

		/// <summary>
		/// 定数バッファのリソース生成、マッピング、および初期値（白色・真下向き・輝度1.0）の設定を行います。
		/// </summary>
		/// <param name="device">DirectX12デバイス</param>
		void Initialize(ID3D12Device* device);

		/// <summary>
		/// ライト情報を更新します。
		/// </summary>
		/// <remarks>
		/// 現在の実装では空です。ImGui等で値を書き換える場合は、このメソッドを通さず
		/// パブリックな data ポインタを通じて直接操作してください。
		/// </remarks>
		void Update();

		/// <summary>
		/// シェーダーで使用するための定数バッファのGPU仮想アドレスを取得します。
		/// </summary>
		/// <returns>定数バッファのGPU仮想アドレス</returns>
		D3D12_GPU_VIRTUAL_ADDRESS GetGPUVirtualAddress() const {
			return constant_.GpuAddress();
		}

		/// <summary>
		/// ライトパラメータを直接操作するためのパブリック変数。
		/// ImGuiからのインスペクター操作等に対応するため公開されています。
		/// </summary>
		ConstBufferData* data = nullptr;

	private:
		FrameConstant<ConstBufferData> constant_;
	};
}