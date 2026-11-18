#pragma once
#include <d3d12.h>
#include <wrl.h>

#include "Math/MyMath.h"
#include "Graphics/FrameConstant.h"

namespace EwanEngine {
	/// <summary>
	/// スポットライト（円錐状の局所光源）のパラメータ管理および定数バッファへの転送を行うクラス。
	/// 3D空間上の特定の位置から指定された方向へ、円錐状に広がる光を表現します。
	/// 内角・外角による境界のボケ（フェードアウト）や、有効/無効の切り替えフラグを制御します。
	/// </summary>
	class SpotLight {
	public:
		/// <summary>
		/// シェーダー（GPU）側に送信する定数バッファ用の構造体。
		/// 16バイトアライメントを満たすように構成されています。
		/// </summary>
		struct ConstBufferData {
			MyMath::Vector4 color;           /// <summary>ライトの光の色 (RGBA)</summary>
			MyMath::Vector3 position;        /// <summary>ライトの3D空間上の位置座標</summary>
			float intensity;                 /// <summary>ライトの輝度（明るさの倍率）</summary>
			MyMath::Vector3 direction;       /// <summary>ライトが照射する方向ベクトル</summary>
			float distance;                  /// <summary>ライトの光が届く最大距離（影響半径）</summary>
			float decay;                     /// <summary>距離に応じた光の減衰率（エネルギー衰退度）</summary>
			float cosAngle;                  /// <summary>スポットライトの照射外角の余弦 (cos)</summary>
			float cosFalloffStart;           /// <summary>スポットライトの光が減衰し始める内角の余弦 (cos)</summary>
			int active;                      /// <summary>ライトの有効/無効フラグ (0で無効、1で有効)</summary>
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
		/// 外部から直接ライトのパラメータ（色、位置、方向、角度など）を書き換えることが可能です。
		/// </summary>
		ConstBufferData* data = nullptr;

	private:
		// 定数バッファ（GPUリソース）
		FrameConstant<ConstBufferData> constant_;
	};
}