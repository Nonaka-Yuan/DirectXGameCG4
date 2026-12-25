#pragma once
#include "Graphics/RenderTexture.h"

namespace EwanEngine {

	/// <summary>
	/// 1フレームの絵の流れで使う描画先。ゲームの絵（HDR と深度）と、仕上げた絵（画面の形式）を、画面と同じ大きさで持ちます。
	/// </summary>
	/// <remarks>
	/// 流れは3段（`Framework/Application.cpp`。`docs/design/rendering.md`）:
	/// 1. BeginScene 〜 EndScene … ゲームの絵（HDR）
	/// 2. BeginFinal 〜 EndFinal … 仕上げた絵（トーンマップの後。UI もここに描く）
	/// 3. 仕上げた絵を画面（`GraphicsDevice::PreDraw` 〜 `PostDraw`）へ写す。Debug の「Game」パネルも同じ絵を貼る
	///
	/// デバイスは「何を描くか」を知らず、ここは「どう画面に出すか」を知りません。
	/// </remarks>
	class SceneRenderTargets {
	public:
		// --- 作る・壊す（EngineContext の表から） ---
		static SceneRenderTargets* GetInstance();
		void Initialize(int width, int height);
		/// <summary>画面の大きさが変わったとき。同じ大きさなら何もしない</summary>
		void Resize(int width, int height);
		void Finalize();

		SceneRenderTargets(const SceneRenderTargets&) = delete;
		SceneRenderTargets& operator=(const SceneRenderTargets&) = delete;

		// --- ゲームの絵（HDR） ---
		/// <summary>描き始める（深度も消す）</summary>
		void BeginScene();
		/// <summary>描画先をゲームの絵に戻す（消さない）。途中で別の絵に描いた後（空を立方体に焼く・プレビューなど）に使う</summary>
		void BindScene();
		void EndScene();
		/// <summary>ゲームの絵を読むハンドル（EndScene の後）</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE GetSceneSrv() const { return scene_.GetSrv(); }

		// --- 仕上げた絵（画面の形式） ---
		/// <summary>描き始める。全画面を塗る絵なので深度は使わない</summary>
		void BeginFinal();
		void EndFinal();
		/// <summary>仕上げた絵を読むハンドル。画面へ写すのも「Game」パネルもこれを見るので、Debug と Release で同じ絵になる</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE GetFinalSrv() const { return final_.GetSrv(); }
		/// <summary>仕上げた絵そのもの（PNG に書くとき。EndFinal の後）</summary>
		GpuResource& GetFinalImage() { return final_.GetResource(); }

		// --- 大きさ ---
		int GetWidth() const { return scene_.GetWidth(); }
		int GetHeight() const { return scene_.GetHeight(); }

	private:
		SceneRenderTargets() = default;

		// --- 持っている物 ---
		RenderTexture scene_;
		DepthTexture depth_;
		RenderTexture final_;
	};
}
