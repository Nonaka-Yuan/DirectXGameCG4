#pragma once
#include <array>

#include <d3d12.h>
#include <wrl.h>

#include "Math/MyMath.h"
#include "Graphics/FrameConstant.h"

namespace EwanEngine {
	/// <summary>
	/// ポイントライト（点光源）のパラメータ管理および定数バッファへの転送を行うクラス。
	/// 3D空間上の特定の位置から全方向へ放射される光を表現します。
	/// 内部で定数バッファリソースを持ち、シェーダー（HLSL）で利用する各種減衰パラメータを管理します。
	/// </summary>
	class PointLight {
	public:
		/// <summary>
		/// シェーダー（GPU）側に送信する定数バッファ用の構造体。
		/// 16バイトアライメントを満たすように構成されています。
		/// </summary>
		struct ConstBufferData {
			MyMath::Vector4 color;     /// <summary>ライトの光の色 (RGBA)</summary>
			MyMath::Vector3 position;  /// <summary>ライトの3D空間上の位置座標</summary>
			float intensity;           /// <summary>ライトの輝度（明るさの倍率）</summary>
			float radius;              /// <summary>ライトの光が届く最大距離（影響半径）</summary>
			float decay;               /// <summary>距離に応じた光の減衰率（エネルギー衰退度）</summary>
			std::array<float, 2> padding; /// <summary>16バイト境界合わせ用のパディング領域</summary>
		};

		/// <summary>
		/// クラスの初期化処理を行います。
		/// </summary>
		/// <param name="device">定数バッファ（リソース）生成に使用するDirectX12デバイス</param>
		void Initialize(ID3D12Device* device);

		/// <summary>
		/// ライトの状態を更新します。
		/// </summary>
		/// <remarks>
		/// 毎フレームのライトの移動や、動的なパラメータ変更による処理をここに記述します。
		/// </remarks>
		void Update();

		/// <summary>
		/// 定数バッファのGPU仮想アドレスを取得します。
		/// </summary>
		/// <returns>描画コマンドのルート記述子やバッファビューの設定に必要なGPU仮想アドレス</returns>
		D3D12_GPU_VIRTUAL_ADDRESS GetGPUVirtualAddress() const {
			return constant_.GpuAddress();
		}

		/// <summary>
		/// CPU 側に置いたライトの値へのポインタ（描くときにそのフレームのリングへ写す）。
		/// 外部から直接ライトのパラメータ（色、位置、減衰など）を書き換えることが可能です。
		/// </summary>
		ConstBufferData* data = nullptr;

	private:
		// 定数バッファ（GPUリソース）
		FrameConstant<ConstBufferData> constant_;
	};
}