#pragma once
#include <cstdint>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/GpuResource.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// 空のシェーダに渡す値
	//=============================================================================


	/// <summary>ProceduralSky.PS.hlsl の SkyParams と同じ並び（16 バイトずつ）。**片方を変えたらもう片方も**</summary>
	struct SkyShaderParams {
		MyMath::Matrix4x4 inverseViewProjection;
		MyMath::Vector3 cameraPosition; int32_t mode;
		MyMath::Vector3 sunDirection; float sunIntensity;
		MyMath::Vector3 sunColor; float sunCosRadius;
		MyMath::Vector3 zenithColor; float exposure;
		MyMath::Vector3 horizonColor; float cloudCoverage;
		MyMath::Vector3 groundColor; float cloudHeight;
		MyMath::Vector2 cloudOffset; float cloudScale; float cloudDensity;
		MyMath::Vector3 cloudColor; int32_t cloudsEnabled;

		/// <summary>mode の 1 の位: グラデーション。2 の位: 太陽の円盤を描かない</summary>
		static constexpr int32_t kModeGradient = 1;
		static constexpr int32_t kModeNoSunDisk = 2;
	};
	static_assert(sizeof(SkyShaderParams) == 64 + 16 * 8, "SkyShaderParams の並びが HLSL とずれています");

	//=============================================================================
	// 空を焼いた立方体の絵
	//=============================================================================


	/// <summary>
	/// 空を立方体の絵に焼き、ざらつきごとにぼかした段（ミップ）を作ります（PBR の映り込みと環境光）。
	/// </summary>
	/// <remarks>
	/// 1. 空のシェーダ（パイプライン "Sky"）で、6つの面に空を描く（太陽の円盤は描かない。太陽は直接光で足すので）。
	/// 2. それを元に、段ごとにざらつきを上げながら GGX のばらつきどおりにぼかす（パイプライン "EnvPrefilter"）。
	///    物は、ざらつきに合わせた段を反射の向きで読み（映り込み）、いちばんぼかした段を法線の向きで読む（拡散の環境光）。
	/// - **空の値（太陽の向き・色・雲の量など）が変わったときだけ焼き直す。** 雲が流れるだけでは焼き直さない
	///   （毎フレーム焼くと重い。映り込みの雲は止まって見える）。
	/// - 焼くと描画先が変わるので、焼いた後は呼んだ側がゲームの絵の描画先に戻す（`SceneRenderTargets::BindScene`）。
	/// </remarks>
	class SkyEnvironment {
	public:
		static constexpr int kSize = 64;
		static constexpr int kMipCount = 6;

		SkyEnvironment() = default;
		SkyEnvironment(const SkyEnvironment&) = delete;
		SkyEnvironment& operator=(const SkyEnvironment&) = delete;
		~SkyEnvironment();

		/// <summary>空の値が前と違えば焼き直す（命令を今のコマンドリストに積む）。焼いたら true</summary>
		bool Update(const SkyShaderParams& sky);

		/// <summary>ぼかした段を持つ立方体の絵（TextureCube の SRV）。まだ焼いていなければ ptr が 0</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE GetSrv() const;
		/// <summary>ざらつき 1 で読む段（いちばん小さい段）</summary>
		float GetMaxMip() const { return static_cast<float>(kMipCount - 1); }
		bool IsReady() const { return baked_; }

	private:
		void Create();
		void DrawFace(D3D12_CPU_DESCRIPTOR_HANDLE rtv, int size);

		GpuResource source_;
		GpuResource prefiltered_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
		uint32_t sourceSrv_ = UINT32_MAX;
		uint32_t prefilteredSrv_ = UINT32_MAX;
		bool baked_ = false;
		/// <summary>前に焼いたときの空の値（向きの行列・雲の流れ・カメラの位置は比べない）</summary>
		SkyShaderParams last_{};
	};
}
