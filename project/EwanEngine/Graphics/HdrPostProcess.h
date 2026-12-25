#pragma once
#include <array>
#include <cstdint>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/GpuResource.h"

namespace EwanEngine {

	class SceneRenderTargets;

	//=============================================================================
	// 仕上げの決まり
	//=============================================================================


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

		// --- 画面の効果。既定は全部「何もしない」（旧 API のゲームとエフェクトのプレビューの見た目は変わらない） ---
		// 色はここでは線形（sRGB から直すのは渡す側）

		/// <summary>色の調整（トーンマップの前の線形の HDR に掛ける）</summary>
		float saturation = 1.0f;
		float contrast = 1.0f;
		/// <summary>色温度・色味（−1〜1。0 でそのまま）</summary>
		float temperature = 0.0f;
		float tint = 0.0f;
		std::array<float, 3> filter = { 1.0f, 1.0f, 1.0f };
		float vignetteIntensity = 0.0f;
		float vignetteSmoothness = 0.5f;
		std::array<float, 3> vignetteColor = { 0.0f, 0.0f, 0.0f };
		float chromaticAberration = 0.0f;
		float radialBlur = 0.0f;
		std::array<float, 2> radialCenter = { 0.5f, 0.5f };
		float grainIntensity = 0.0f;
		float grainSize = 1.5f;
		/// <summary>粒の模様を変える種（毎フレーム変えると粒が動く）</summary>
		float grainSeed = 0.0f;
		float flashIntensity = 0.0f;
		std::array<float, 3> flashColor = { 1.0f, 1.0f, 1.0f };
	};

	//=============================================================================
	// ブルームとトーンマップ
	//=============================================================================


	/// <summary>
	/// HDR のゲームの絵（オフスクリーン）に、ブルームとトーンマップを掛けて画面の絵（ポストエフェクトの結果）にします。
	/// </summary>
	/// <remarks>
	/// - ゲームの絵は `kSceneColorFormat`（16bit の小数）で、1 を超える明るさを持てる。
	///   画面に出す前にここで1回だけ丸める（物ごと・空ごとに丸めると、明るさの基準がそろわない）。
	/// - 決まりは毎フレーム `SetFrameSettings` で受け取る（ECS では RenderSystem が PostProcess 部品から）。
	///   受け取らなかったフレームは既定（丸めない・sRGB に直さない・にじまない）＝旧 API のゲームの今までの見た目。
	/// - ブルーム: 明るい所だけを半分の大きさに取り出し、さらに半分ずつ縮めてから（最大6段）、
	///   小さいほうから拡大して足し戻す。縮めるほど広くにじむので、近くは鋭く遠くは柔らかい光になる。
	/// - 画面の効果（色の調整・ビネット・色収差・ラジアルブラー・粒・フラッシュ）は、トーンマップと同じ1パスの中で掛ける
	///   （どれも「その画素の色と、近くの数点」だけで決まるので、パスを増やさない。Tonemap.PS.hlsl に順番を書いてある）。
	/// - ブルームの縮小した絵はここが持ち、画面の大きさが変わったら作り直す（前の物は GPU が使い終わってから捨てる）。
	/// </remarks>
	class HdrPostProcess {
	public:
		// --- 作る・壊す ---
		/// <summary>ゲームの絵（オフスクリーン）を仕上げる、エンジンに1つの物</summary>
		static HdrPostProcess* GetInstance();

		/// <summary>
		/// 自分の描画先を仕上げたいときは、別に作って持つ（エフェクトエディタのプレビュー）。ブルームの縮小した絵は持ち主ごと
		/// </summary>
		HdrPostProcess() = default;
		~HdrPostProcess();
		HdrPostProcess(const HdrPostProcess&) = delete;
		HdrPostProcess& operator=(const HdrPostProcess&) = delete;

		// --- 仕上げる ---
		/// <summary>このフレームの決まり。Resolve で使ったら既定に戻る</summary>
		void SetFrameSettings(const HdrSettings& settings) { settings_ = settings; }

		/// <summary>
		/// ブルームを作り、ポストエフェクトの結果へトーンマップして描く。**オフスクリーンを描き終えた後に呼ぶ**。
		/// 終わったとき、描画先はポストエフェクトの結果（画面の絵）のまま（この後に UI を描く）
		/// </summary>
		/// <param name="targets">読む絵（ゲームの絵）と描く絵（仕上げた絵）の持ち主</param>
		/// <param name="grayscale">白黒にする（デバッグの PostEffect パネルの Grayscale）</param>
		void Resolve(SceneRenderTargets& targets, bool grayscale);

		/// <summary>
		/// 好きな HDR の絵（src。テクスチャとして読める状態）を、好きな描画先（dst。kDisplayFormat・描画先の状態）へ仕上げる。
		/// 終わったとき、描画先は dst のまま
		/// </summary>
		void ResolveTo(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, int srcWidth, int srcHeight,
			D3D12_CPU_DESCRIPTOR_HANDLE dst, int dstWidth, int dstHeight);

		// --- 終了 ---
		void Finalize();

	private:
		// --- ブルームの縮小した絵の段 ---
		static constexpr int kMaxLevels = 6;
		struct Level {
			GpuResource texture;
			D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
			uint32_t srvIndex = UINT32_MAX;
			int width = 0;
			int height = 0;
		};

		// --- 描く道具 ---
		/// <summary>ブルームを作る。にじみの絵（作らなければ src）と、トーンマップで足す強さを返す</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE BuildBloom(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, int width, int height, float& outIntensity);
		/// <summary>今の描画先へトーンマップ（全画面の三角形1枚）</summary>
		void DrawTonemap(const HdrSettings& settings, D3D12_GPU_DESCRIPTOR_HANDLE src, D3D12_GPU_DESCRIPTOR_HANDLE bloom, float bloomIntensity, bool grayscale, float aspect);
		void EnsureLevels(int width, int height);
		void ReleaseLevels();
		/// <summary>全画面の三角形1枚で、src を読んで target へ描く</summary>
		void DrawPass(const char* pipeline, bool additive, Level& target, D3D12_GPU_DESCRIPTOR_HANDLE src, const void* params, size_t paramsSize);

		// --- 持ち物 ---
		HdrSettings settings_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
		std::array<Level, kMaxLevels> levels_;
		int levelCount_ = 0;
		int builtWidth_ = 0;
		int builtHeight_ = 0;
	};
}
