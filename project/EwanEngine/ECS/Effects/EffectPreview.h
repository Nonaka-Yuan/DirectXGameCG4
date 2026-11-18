#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/GpuResource.h"
#include "Graphics/HdrPostProcess.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	class EffectDrawer;
	class EffectInstance;

	/// <summary>
	/// エフェクトエディタのプレビュー。ゲームの絵とは別の、自分の描画先（正方形の HDR の絵と深さ）にエフェクトだけを描き、
	/// ゲームと同じ仕上げ（ブルーム・トーンマップ）を掛けて、ImGui に出せる絵にする。
	/// </summary>
	/// <remarks>
	/// - 背景は暗い色と床のグリッド（パイプライン EffectGrid。床は深さも書くので、エフェクトが床に隠れる）。
	/// - 仕上げは自分の HdrPostProcess で（ブルームの縮小した絵はプレビュー用に別に持つ）。
	/// - **ゲームの描画の途中（Draw）で呼ぶ。描画先とビューポートが変わるので、呼んだ側が戻す**（`DirectXCommon::BindOffscreen`）。
	/// - 大きさが変わったら作り直す（前の物は GPU が使い終わってから捨てる）。
	/// </remarks>
	class EffectPreview {
	public:
		/// <summary>見る向き。target のまわりを回る（yaw は Y 軸回り、pitch は見下ろす角度。度）</summary>
		struct View {
			float yawDegrees = 30.0f;
			float pitchDegrees = 20.0f;
			float distance = 7.0f;
			MyMath::Vector3 target = { 0.0f, 1.0f, 0.0f };
			float fovDegrees = 45.0f;
		};

		// --- 作る・壊す ---
		EffectPreview();
		~EffectPreview();
		EffectPreview(const EffectPreview&) = delete;
		EffectPreview& operator=(const EffectPreview&) = delete;

		// --- 描画 ---
		/// <summary>描く。size は正方形の一辺（画素）。background は背景の明るさ（0〜1）</summary>
		void Render(int size, const View& view, const std::vector<const EffectInstance*>& instances, const std::vector<bool>* hiddenNodes,
			bool grid, float background, EffectDrawer& drawer);

		// --- 絵を渡す ---
		/// <summary>仕上げた絵（ImGui::Image に渡す）。まだ一度も描いていなければ ptr が 0</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE GetImage() const;
		int GetSize() const { return size_; }
		/// <summary>前に描いた物の数</summary>
		int GetLastDrawn() const { return lastDrawn_; }

		/// <summary>仕上げた絵を PNG に書く（窓口の effecteditor.capture）。GPU を待つので、フレームの絵ができた後（EngineCommands::RunAfterFinalImage）で呼ぶ</summary>
		bool Capture(const std::wstring& path, std::string& error);

	private:
		// --- 描画先を作る・捨てる ---
		void Ensure(int size);
		void Release();

		// --- 持っている物 ---
		GpuResource color_;
		GpuResource depth_;
		GpuResource display_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
		uint32_t colorSrv_ = UINT32_MAX;
		uint32_t displaySrv_ = UINT32_MAX;
		int size_ = 0;
		int lastDrawn_ = 0;
		HdrPostProcess post_;
	};
}
