#pragma once
#include "Graphics/GpuResource.h"
#include <d3d12.h>
#include <wrl.h>
#include <array>
#include <cstdint>

namespace EwanEngine {

	/// <summary>HDR のゲームの絵を画面の絵にするときの決まり（1フレームぶん）</summary>
	struct HdrSettings {
		enum class Tonemap { kNone, kAces, kReinhard };
		/// <summary>明るさの丸め方。kNone は 1 を超えた所を切るだけ（旧 API のゲームの見た目のまま）</summary>
		Tonemap tonemap = Tonemap::kNone;
		/// <summary>線形の明るさを画面の sRGB に直すか（光の計算を線形でしている絵だけ true）</summary>
		bool encodeSrgb = false;
		/// <summary>丸める前に掛ける明るさ</summary>
		float exposure = 1.0f;
		bool bloom = false;
		/// <summary>にじみ始める明るさ（これより暗い所はにじまない）と、その境目のなめらかさ</summary>
		float bloomThreshold = 1.0f;
		float bloomKnee = 0.5f;
		/// <summary>にじみを足す強さ</summary>
		float bloomIntensity = 0.15f;
		/// <summary>にじみの広がり（拡大のときに見る範囲。1 で隣の画素まで）</summary>
		float bloomRadius = 1.0f;
	};

	/// <summary>
	/// HDR のゲームの絵（オフスクリーン）に、ブルームとトーンマップを掛けて画面の絵（ポストエフェクトの結果）にします。
	/// </summary>
	/// <remarks>
	/// - ゲームの絵は `DirectXCommon::kSceneColorFormat`（16bit の小数）で、1 を超える明るさを持てる。
	///   画面に出す前にここで1回だけ丸める（物ごと・空ごとに丸めると、明るさの基準がそろわない）。
	/// - 決まりは毎フレーム `SetFrameSettings` で受け取る（ECS では RenderSystem が PostProcess 部品から）。
	///   受け取らなかったフレームは既定（丸めない・sRGB に直さない・にじまない）＝旧 API のゲームの今までの見た目。
	/// - ブルーム: 明るい所だけを半分の大きさに取り出し、さらに半分ずつ縮めてから（最大6段）、
	///   小さいほうから拡大して足し戻す。縮めるほど広くにじむので、近くは鋭く遠くは柔らかい光になる。
	/// - ブルームの縮小した絵はここが持ち、画面の大きさが変わったら作り直す（前の物は GPU が使い終わってから捨てる）。
	/// </remarks>
	class HdrPostProcess {
	public:
		static HdrPostProcess* GetInstance();

		/// <summary>このフレームの決まり。Resolve で使ったら既定に戻る</summary>
		void SetFrameSettings(const HdrSettings& settings) { settings_ = settings; }

		/// <summary>
		/// ブルームを作り、ポストエフェクトの結果へトーンマップして描く。**オフスクリーンを描き終えた後に呼ぶ**。
		/// 終わったとき、描画先はポストエフェクトの結果（画面の絵）のまま（この後に UI を描く）
		/// </summary>
		/// <param name="grayscale">白黒にする（デバッグの PostEffect パネルの Grayscale）</param>
		void Resolve(bool grayscale);

		void Finalize();

	private:
		static constexpr int kMaxLevels = 6;
		struct Level {
			GpuResource texture;
			D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
			uint32_t srvIndex = UINT32_MAX;
			int width = 0;
			int height = 0;
		};

		void EnsureLevels(int width, int height);
		void ReleaseLevels();
		/// <summary>全画面の三角形1枚で、src を読んで target へ描く</summary>
		void DrawPass(const char* pipeline, bool additive, Level& target, D3D12_GPU_DESCRIPTOR_HANDLE src, const void* params, size_t paramsSize);

		HdrSettings settings_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
		std::array<Level, kMaxLevels> levels_;
		int levelCount_ = 0;
		int builtWidth_ = 0;
		int builtHeight_ = 0;
	};
}
