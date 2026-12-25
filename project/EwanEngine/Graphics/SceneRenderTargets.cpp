#include "SceneRenderTargets.h"

#include <array>

#include "Base/GraphicsDevice.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>2枚の絵を消す色。全画面を塗るので普段は見えない。見えたら、どこかの描き漏らし</summary>
		constexpr std::array<float, 4> kClearColor = { 0.1f, 0.2f, 0.3f, 1.0f };

		// ===== シェーダから読む物のヒープをつなぐ =====
		void BindSrvHeap() {
			GraphicsDevice* dx = GraphicsDevice::GetInstance();
			const std::array<ID3D12DescriptorHeap*, 1> heaps = { dx->GetSrvHeap() };
			dx->GetCommandList()->SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== ただ1つの置き場所を返す =====
	SceneRenderTargets* SceneRenderTargets::GetInstance() {
		static SceneRenderTargets instance;
		return &instance;
	}

	// ===== 作る =====
	void SceneRenderTargets::Initialize(int width, int height) {
		scene_.Create(width, height, kSceneColorFormat, kClearColor);
		depth_.Create(width, height);
		final_.Create(width, height, kDisplayFormat, kClearColor);
	}

	// ===== 画面の大きさに合わせて作り直す =====
	void SceneRenderTargets::Resize(int width, int height) {
		if (width == GetWidth() && height == GetHeight()) { return; }
		Initialize(width, height);
	}

	// ===== 壊す（GraphicsDevice より先に。EngineContext の表の順番で守る） =====
	void SceneRenderTargets::Finalize() {
		scene_.Release();
		depth_.Release();
		final_.Release();
	}

	//=============================================================================
	// ゲームの絵
	//=============================================================================


	// ===== 描き始める =====
	void SceneRenderTargets::BeginScene() {
		scene_.BeginDraw(&depth_);
		BindSrvHeap();
	}

	// ===== 描画先をゲームの絵に戻す =====
	void SceneRenderTargets::BindScene() { scene_.Bind(&depth_); }

	// ===== 描き終える =====
	void SceneRenderTargets::EndScene() { scene_.EndDraw(); }

	//=============================================================================
	// 仕上げた絵
	//=============================================================================


	// ===== 描き始める =====
	void SceneRenderTargets::BeginFinal() {
		final_.BeginDraw();
		BindSrvHeap();
	}

	// ===== 描き終える =====
	void SceneRenderTargets::EndFinal() { final_.EndDraw(); }
}
