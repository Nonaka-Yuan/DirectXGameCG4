# `DirectXCommon` を `GraphicsDevice` に整理する（手順書）

2026-12-15 に作った手順書。2026-12-25 に入れた（ユーザーに頼まれて Claude が実装。確かめたことは最後の「確かめたこと」）。行番号は `f0c1c1f` の時点の物。

## 何を・なぜ
`DirectXCommon` は名前から受け持ちが分からず、実際に「GPU の土台」と「ゲームの絵の作り方」の両方を持っている。
**先に関係のない仕事を外へ出し、残った物に合う名前を付ける。**

- 分ける基準: **「ゲームの絵の作り方を変えたら、このコードも変わるか」**。変わる物は外に出す。
- 見た目と挙動は変えない。

| 外す物 | 行き先 |
|---|---|
| 描画先の形式（`kSceneColorFormat`・`kDisplayFormat`。深度の形式も1か所に） | `Graphics/RenderFormats.h`（新） |
| リークの確認（`D3DResourceLeakChecker`） | `Base/GpuCheck` |
| PNG への書き出し（`Capture…` 4つ） | `Graphics/TextureCapture`（新。関数1つ） |
| 描画先の絵を作る（`CreateRenderTexture`・深度バッファ） | `Graphics/RenderTexture`（新。`RenderTexture` と `DepthTexture`） |
| ゲームの絵と仕上げた絵（`…Offscreen`・`…PostEffect`） | `Graphics/SceneRenderTargets`（新） |
| どこからも呼ばれていない取得関数 4つ | 消す |

残る物: デバイス・キュー・コマンドリスト・フェンス・スワップチェーン（`PreDraw` / `PostDraw`）・2フレーム同時の管理・SRV の枠・バッファとビューの作成・`ReportDeviceRemoved`・`SetRenderTargetFormat`（コマンドリストの今の状態なので）。

### 名前の対応
| 今 | 後 |
|---|---|
| `PreDrawToOffscreen` / `PostDrawToOffscreen` | `SceneRenderTargets::BeginScene` / `EndScene` |
| `BindOffscreen` | `SceneRenderTargets::BindScene` |
| `GetSurfaceSRV` | `SceneRenderTargets::GetSceneSrv` |
| `PreDrawToPostEffect` / `PostDrawToPostEffect` | `SceneRenderTargets::BeginFinal` / `EndFinal` |
| `GetPostEffectSRV` | `SceneRenderTargets::GetFinalSrv` |
| `CaptureFinalImage` | `SaveTextureToPng(sceneTargets.GetFinalImage(), …)` |
| `CaptureScreen` | `SaveTextureToPng(GetBackBuffer(), …)` |
| `CaptureTexture(絵, …)` | `SaveTextureToPng(絵, …)` |

### 設計の要点
- **`RenderTexture` は「描画先にもテクスチャにもなる絵1枚」。** 同じ作り方が `DirectXCommon`・`EffectPreview`・`UIPreview` の3か所にあったのを1つにする。消す色を作るときに覚えるので、「作ったときと違う色で消す」間違いも起きない。
- **`SceneRenderTargets` は画面への出し方を知らず、デバイスは何を描くかを知らない。** つなぐのは `Application.cpp` だけ。
- `HdrPostProcess::Resolve` は `SceneRenderTargets&` を引数で受け取る。`Graphics/` から `Framework/EngineContext` を見に行かないため。ほかの呼び出し元（Framework・ECS）は `EngineContext::Get().SceneTargets()` から取る。
- 画面へ写すとき（`PreDraw`）は深度をつながない。仕上げた絵を写して ImGui を重ねるだけで、`CopyImage` のパイプラインも深度なし。ImGui の `DSVFormat` も合わせて `UNKNOWN` にする。
- SRV の番号 3・4 を描画先の専用に空けておくのをやめ、ほかと同じく借りる。予約は ImGui の 0 番だけになる。

### まだやらないこと
- SRV の枠の貸し借りを別のクラスに: 返却が `RecycleFrame`（フレームの回収）と結びついているので、必要になってから。
- `HdrPostProcess` のブルームの段と `SkyEnvironment` の立方体を `RenderTexture` に寄せる: 段や面を持つので形が違う。

## 進める順番
**1〜3 を続けて入れてからビルドする**（途中の形ではビルドを確かめていない）。通ってテストも済んだら 4 の名前の変更。コミットを分けるなら「1〜3」と「4」の2つ（混ぜると、動きの変更が名前の差分に埋もれる）。

始める前に、比べるための値を取っておく: Sandbox を Debug で開き、窓口の `stats` の `srvInUse` と `screenshot`。

---

## 1. 新しいファイルを足す
どれも UTF-8 BOM・CRLF で作り、`EwanEngine.vcxproj` と `.vcxproj.filters`（フィルターは `Graphics`）の両方に足す。

### ① `Graphics/RenderFormats.h`
```cpp
#pragma once
#include <dxgiformat.h>

namespace EwanEngine {

	//=============================================================================
	// 描画先の形式の決まり
	//=============================================================================


	/// <summary>
	/// ゲームの絵の色の形式。1 を超える明るさを持てる HDR（16bit の小数）。
	/// 最後に HdrPostProcess がトーンマップして kDisplayFormat の絵にする
	/// </summary>
	inline constexpr DXGI_FORMAT kSceneColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

	/// <summary>画面に出す絵（仕上げた絵・スワップチェーン・エディタのプレビュー）の色の形式</summary>
	inline constexpr DXGI_FORMAT kDisplayFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

	/// <summary>深度の形式。深度を使う PSO は全部この形式で作る（描画先の深度もこれに合わせる）</summary>
	inline constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
}
```

### ② `Graphics/RenderTexture.h`
```cpp
#pragma once
#include <array>
#include <cstdint>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/GpuResource.h"
#include "Graphics/RenderFormats.h"

namespace EwanEngine {

	//=============================================================================
	// 深度
	//=============================================================================


	/// <summary>深度の絵（kDepthFormat）と、その DSV。色の描画先（RenderTexture）と組で使う</summary>
	class DepthTexture {
	public:
		// --- 作る・捨てる ---
		DepthTexture() = default;
		~DepthTexture() { Release(); }
		DepthTexture(const DepthTexture&) = delete;
		DepthTexture& operator=(const DepthTexture&) = delete;

		/// <summary>作る。前の物があれば、GPU が使い終わってから捨てる</summary>
		void Create(int width, int height);
		/// <summary>GPU が使い終わってから捨てる。持っていなければ何もしない</summary>
		void Release();

		// --- 取得 ---
		D3D12_CPU_DESCRIPTOR_HANDLE GetDsv() const { return dsvHeap_->GetCPUDescriptorHandleForHeapStart(); }

	private:
		// --- 持っている物 ---
		GpuResource texture_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
	};

	//=============================================================================
	// 描画先にもテクスチャにもなる絵
	//=============================================================================


	/// <summary>
	/// 描画先にもテクスチャにもなる絵1枚（リソース・RTV・SRV・大きさ・形式・消す色のひと組）。
	/// </summary>
	/// <remarks>
	/// <code>
	/// color.Create(width, height, kSceneColorFormat, kClearColor);   // 大きさが変わったときだけ
	/// color.BeginDraw(&amp;depth);   // 描く形にして、描画先にして、消す
	/// ...描く...
	/// color.EndDraw();              // シェーダと ImGui が読める形に戻す
	/// </code>
	/// - **BeginDraw と Bind は描画先とビューポートを変える。** ゲームの絵の途中で使ったら、呼んだ側が戻す（`SceneRenderTargets::BindScene`）。
	/// - 消す色は作るときに決める（作ったときの ClearValue と違う色で消すと、DX12 の警告が出て遅くなる）。
	/// - 捨てるのは GPU が使い終わってから（`Release`。デストラクタも同じ）。
	/// </remarks>
	class RenderTexture {
	public:
		// --- 作る・捨てる ---
		RenderTexture() = default;
		~RenderTexture() { Release(); }
		RenderTexture(const RenderTexture&) = delete;
		RenderTexture& operator=(const RenderTexture&) = delete;

		/// <summary>作る。前の物があれば、GPU が使い終わってから捨てる（SRV の番号も変わる）</summary>
		void Create(int width, int height, DXGI_FORMAT format, const std::array<float, 4>& clearColor);
		/// <summary>GPU が使い終わってから捨てる。持っていなければ何もしない</summary>
		void Release();

		// --- 描く ---
		/// <summary>描く形にして描画先にし、決めた色（と深度）で消す。depth が null なら深度なし</summary>
		void BeginDraw(const DepthTexture* depth = nullptr);
		/// <summary>描画先にするだけ（消さない・状態も変えない）。BeginDraw と EndDraw の間に、別の絵へ描いて戻ってきたとき</summary>
		void Bind(const DepthTexture* depth = nullptr);
		/// <summary>描き終える。シェーダと ImGui が読める形に戻す</summary>
		void EndDraw();

		// --- 取得 ---
		explicit operator bool() const { return static_cast<bool>(texture_); }
		int GetWidth() const { return width_; }
		int GetHeight() const { return height_; }
		D3D12_CPU_DESCRIPTOR_HANDLE GetRtv() const { return rtvHeap_->GetCPUDescriptorHandleForHeapStart(); }
		/// <summary>シェーダや ImGui::Image に渡すハンドル。まだ作っていなければ ptr が 0</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE GetSrv() const;
		GpuResource& GetResource() { return texture_; }

	private:
		// --- 持っている物 ---
		GpuResource texture_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
		uint32_t srvIndex_ = UINT32_MAX;
		int width_ = 0;
		int height_ = 0;
		DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
		std::array<float, 4> clearColor_{};
	};
}
```

### ③ `Graphics/RenderTexture.cpp`
```cpp
#include "RenderTexture.h"

#include <utility>

#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== 描画先にできる 2D の絵を1枚作る =====
		void CreateTarget(GpuResource& target, int width, int height, D3D12_RESOURCE_FLAGS flags,
			D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE& clear) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			desc.Width = static_cast<UINT64>(width);
			desc.Height = static_cast<UINT>(height);
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.Format = clear.Format;
			desc.SampleDesc.Count = 1;
			desc.Flags = flags;
			D3D12_HEAP_PROPERTIES heap{};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			EW_CHECK_HR(DirectXCommon::GetInstance()->GetDevice()->CreateCommittedResource(
				&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear, IID_PPV_ARGS(&resource)));
			target.Attach(std::move(resource), state);
		}

		// ===== ビュー1つぶんの置き場を作る =====
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> CreateViewHeap(D3D12_DESCRIPTOR_HEAP_TYPE type) {
			D3D12_DESCRIPTOR_HEAP_DESC desc{};
			desc.Type = type;
			desc.NumDescriptors = 1;
			Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap;
			EW_CHECK_HR(DirectXCommon::GetInstance()->GetDevice()->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)));
			return heap;
		}
	}

	//=============================================================================
	// 深度
	//=============================================================================


	// ===== 作る =====
	void DepthTexture::Create(int width, int height) {
		Release();
		D3D12_CLEAR_VALUE clear{};
		clear.Format = kDepthFormat;
		clear.DepthStencil.Depth = 1.0f;
		CreateTarget(texture_, width, height, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE, clear);
		dsvHeap_ = CreateViewHeap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
		DirectXCommon::GetInstance()->GetDevice()->CreateDepthStencilView(texture_.Get(), nullptr, GetDsv());
	}

	// ===== GPU の後で捨てる =====
	void DepthTexture::Release() {
		// 空なら DirectXCommon に触らない（プログラムの最後に、DirectXCommon より後で壊れることがある）
		if (!texture_) { return; }
		DirectXCommon::GetInstance()->ReleaseAfterGpu(std::move(texture_.resource));
		texture_.Reset();
		dsvHeap_.Reset();
	}

	//=============================================================================
	// 描画先にもテクスチャにもなる絵: 作る・捨てる
	//=============================================================================


	// ===== 作る =====
	void RenderTexture::Create(int width, int height, DXGI_FORMAT format, const std::array<float, 4>& clearColor) {
		Release();
		DirectXCommon* dx = DirectXCommon::GetInstance();
		width_ = width;
		height_ = height;
		format_ = format;
		clearColor_ = clearColor;

		// --- 絵と RTV ---
		D3D12_CLEAR_VALUE clear{};
		clear.Format = format;
		for (size_t i = 0; i < clearColor.size(); ++i) { clear.Color[i] = clearColor[i]; }
		CreateTarget(texture_, width, height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, clear);
		rtvHeap_ = CreateViewHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		dx->GetDevice()->CreateRenderTargetView(texture_.Get(), nullptr, GetRtv());

		// --- シェーダと ImGui から読む SRV ---
		srvIndex_ = dx->AllocateSrvIndex();
		D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
		srv.Format = format;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = 1;
		dx->GetDevice()->CreateShaderResourceView(texture_.Get(), &srv, dx->GetSrvCPUHandle(srvIndex_));
	}

	// ===== GPU の後で捨てる =====
	void RenderTexture::Release() {
		// 空なら DirectXCommon に触らない（プログラムの最後に、DirectXCommon より後で壊れることがある）
		if (!texture_) { return; }
		DirectXCommon* dx = DirectXCommon::GetInstance();
		dx->ReleaseAfterGpu(std::move(texture_.resource));
		texture_.Reset();
		dx->FreeSrvIndex(srvIndex_);
		srvIndex_ = UINT32_MAX;
		rtvHeap_.Reset(); // RTV は CPU 側の物で、命令を積んだ時点で写されている。待たずに捨ててよい
		width_ = 0;
		height_ = 0;
	}

	//=============================================================================
	// 描画先にもテクスチャにもなる絵: 描く
	//=============================================================================


	// ===== 描き始める（描画先にして消す） =====
	void RenderTexture::BeginDraw(const DepthTexture* depth) {
		ID3D12GraphicsCommandList* commandList = DirectXCommon::GetInstance()->GetCommandList();
		TransitionNow(commandList, texture_, D3D12_RESOURCE_STATE_RENDER_TARGET);
		Bind(depth);
		commandList->ClearRenderTargetView(GetRtv(), clearColor_.data(), 0, nullptr);
		if (depth) { commandList->ClearDepthStencilView(depth->GetDsv(), D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr); }
	}

	// ===== 描画先にする（消さない） =====
	void RenderTexture::Bind(const DepthTexture* depth) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		const D3D12_CPU_DESCRIPTOR_HANDLE rtv = GetRtv();
		if (depth) {
			const D3D12_CPU_DESCRIPTOR_HANDLE dsv = depth->GetDsv();
			commandList->OMSetRenderTargets(1, &rtv, false, &dsv);
		} else {
			commandList->OMSetRenderTargets(1, &rtv, false, nullptr);
		}
		// PSO は描画先の形式で選ばれる（GraphicsPipeline）
		dx->SetRenderTargetFormat(format_);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, width_, height_ };
		commandList->RSSetViewports(1, &viewport);
		commandList->RSSetScissorRects(1, &scissor);
	}

	// ===== 描き終える =====
	void RenderTexture::EndDraw() {
		TransitionNow(DirectXCommon::GetInstance()->GetCommandList(), texture_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	// ===== 読むためのハンドル =====
	D3D12_GPU_DESCRIPTOR_HANDLE RenderTexture::GetSrv() const {
		if (srvIndex_ == UINT32_MAX) { return D3D12_GPU_DESCRIPTOR_HANDLE{ 0 }; }
		return DirectXCommon::GetInstance()->GetSrvGPUHandle(srvIndex_);
	}
}
```

- **`Release` は空なら何もしない**（`DirectXCommon` に触らない）。`SceneRenderTargets` は static なので、デストラクタはデバイスが消えた後に走る。そこで `GetInstance()` を呼ぶと、新しいデバイスの入れ物を作ってしまう。
- 大きさを変えて作り直すと SRV の番号が変わる。**ハンドルは覚えておかず、使うときに毎回 `GetSrv()` で取る**（今の呼び出し元は全部そうなっている）。

### ④ `Graphics/SceneRenderTargets.h`
```cpp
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
	/// 3. 仕上げた絵を画面（`DirectXCommon::PreDraw` 〜 `PostDraw`）へ写す。Debug の「Game」パネルも同じ絵を貼る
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
```

### ⑤ `Graphics/SceneRenderTargets.cpp`
```cpp
#include "SceneRenderTargets.h"

#include <array>

#include "Base/DirectXCommon.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>2枚の絵を消す色。全画面を塗るので普段は見えない。見えたら、どこかの描き漏らし</summary>
		constexpr std::array<float, 4> kClearColor = { 0.1f, 0.2f, 0.3f, 1.0f };

		// ===== シェーダから読む物のヒープをつなぐ =====
		void BindSrvHeap() {
			DirectXCommon* dx = DirectXCommon::GetInstance();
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

	// ===== 壊す（DirectXCommon より先に。EngineContext の表の順番で守る） =====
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
```

### ⑥ `Graphics/TextureCapture.h`
```cpp
#pragma once
#include <string>

#include "Graphics/GpuResource.h"

namespace EwanEngine {

	/// <summary>
	/// 描き終えた絵（kDisplayFormat）を PNG に書きます。終わったとき、絵は呼ぶ前と同じ状態に戻っています。
	/// </summary>
	/// <remarks>
	/// GPU の完了を待つので、そのフレームは少し止まります。コマンドリストも開き直すので、
	/// **呼んだ後に続けて描くなら、描画先・ビューポート・ディスクリプタヒープを設定し直してください。**
	/// </remarks>
	/// <returns>書けたか。失敗の理由は error へ</returns>
	bool SaveTextureToPng(GpuResource& texture, const std::wstring& path, std::string& error);
}
```

### ⑦ `Graphics/TextureCapture.cpp`
```cpp
#include "TextureCapture.h"

#include <cstring>
#include <filesystem>
#include <format>

#include "externals/DirectXTex/DirectXTex.h"

#include "Base/DirectXCommon.h"
#include "Base/GpuCheck.h"
#include "Graphics/RenderFormats.h"

namespace EwanEngine {

	//=============================================================================
	// 絵を PNG に書き出す
	//=============================================================================


	// ===== 描き終えた絵を PNG に書く =====
	bool SaveTextureToPng(GpuResource& texture, const std::wstring& path, std::string& error) {
		if (!texture) { error = "no image"; return false; }
		const D3D12_RESOURCE_DESC desc = texture.Get()->GetDesc();
		// 下で 1画素 4 バイトとして写すので、HDR の絵などは断る
		if (desc.Format != kDisplayFormat) { error = "the image is not in the display format"; return false; }

		DirectXCommon* dx = DirectXCommon::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();

		// --- 読み戻し用のバッファを作る ---
		// テクスチャは行の幅が 256 バイト境界にそろうので、その並びで読み戻し用のバッファへ写す
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
		UINT rows = 0;
		UINT64 rowBytes = 0;
		UINT64 totalBytes = 0;
		device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);

		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC bufferDesc{};
		bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		bufferDesc.Width = totalBytes;
		bufferDesc.Height = 1;
		bufferDesc.DepthOrArraySize = 1;
		bufferDesc.MipLevels = 1;
		bufferDesc.SampleDesc.Count = 1;
		bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		EW_CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)));

		// --- GPU でバッファへ写す（終わったら元の状態に戻す） ---
		const D3D12_RESOURCE_STATES before = texture.state;
		TransitionNow(commandList, texture, D3D12_RESOURCE_STATE_COPY_SOURCE);
		D3D12_TEXTURE_COPY_LOCATION dst{};
		dst.pResource = readback.Get();
		dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		dst.PlacedFootprint = footprint;
		D3D12_TEXTURE_COPY_LOCATION src{};
		src.pResource = texture.Get();
		src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		src.SubresourceIndex = 0;
		commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
		TransitionNow(commandList, texture, before);

		// ここまでを GPU に流して終わるのを待つ（この後のフレームの記録は、新しく開き直したリストへ続く）
		dx->WaitForGPU();

		// --- 画像にして PNG に書く ---
		uint8_t* mapped = nullptr;
		const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(totalBytes) };
		EW_CHECK_HR(readback->Map(0, &readRange, reinterpret_cast<void**>(&mapped)));
		DirectX::ScratchImage image;
		HRESULT hr = image.Initialize2D(kDisplayFormat, footprint.Footprint.Width, footprint.Footprint.Height, 1, 1);
		if (SUCCEEDED(hr)) {
			const DirectX::Image* out = image.GetImage(0, 0, 0);
			for (UINT y = 0; y < footprint.Footprint.Height; ++y) {
				uint8_t* row = out->pixels + y * out->rowPitch;
				std::memcpy(row, mapped + footprint.Offset + y * footprint.Footprint.RowPitch, footprint.Footprint.Width * 4);
				// 描画先の a は合成の都合の値なので、画像としては不透明にする
				for (UINT x = 0; x < footprint.Footprint.Width; ++x) { row[x * 4 + 3] = 255; }
			}
			std::filesystem::create_directories(std::filesystem::path(path).parent_path());
			hr = DirectX::SaveToWICFile(*out, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str());
		}
		const D3D12_RANGE noWrite{ 0, 0 };
		readback->Unmap(0, &noWrite);
		if (FAILED(hr)) {
			error = std::format("cannot write PNG (HRESULT 0x{:08X})", static_cast<unsigned>(hr));
			return false;
		}
		return true;
	}
}
```

中身は今の `CaptureResource` とほぼ同じ。違うのは2つ:
- 戻す状態を引数でもらわず、`GpuResource` が覚えている「呼ぶ前の状態」に戻す。
- 画面の形式でない絵（HDR など）は断る。今は1画素 4 バイトと決めつけて写すので、渡すと壊れた PNG になる。

---

## 2. `DirectXCommon` から外す

### ① `Base/GpuCheck.h`（`CheckHResult` の宣言の後に足す）
```diff
@@ 今の 14 行目あたり
 	void CheckHResult(HRESULT hr, const char* expression, const char* file, int line);
+
+	/// <summary>
+	/// 消えるときに、生き残っている DirectX の物を出力ウィンドウに報告します（片付け漏れの確認）。
+	/// **いちばん最初に作り、いちばん最後に消える所に置くこと**（`Run` の頭）
+	/// </summary>
+	struct D3DResourceLeakChecker {
+		D3DResourceLeakChecker() = default;
+		~D3DResourceLeakChecker();
+		D3DResourceLeakChecker(const D3DResourceLeakChecker&) = delete;
+		D3DResourceLeakChecker& operator=(const D3DResourceLeakChecker&) = delete;
+	};
 }
```

### ② `Base/GpuCheck.cpp`
```diff
@@ 今の 6 行目あたり
 
-#include <dxgi.h>
+#include <dxgi1_6.h>
+#include <dxgidebug.h>
+#include <wrl.h>
 
@@ 今の 52 行目あたり
 	}
+
+	//=============================================================================
+	// リークの確認
+	//=============================================================================
+
+
+	// ===== 生き残っている物を報告する =====
+	D3DResourceLeakChecker::~D3DResourceLeakChecker() {
+		Microsoft::WRL::ComPtr<IDXGIDebug1> debug;
+		if (SUCCEEDED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&debug)))) {
+			debug->ReportLiveObjects(DXGI_DEBUG_ALL, DXGI_DEBUG_RLO_ALL);
+			debug->ReportLiveObjects(DXGI_DEBUG_APP, DXGI_DEBUG_RLO_ALL);
+			debug->ReportLiveObjects(DXGI_DEBUG_D3D12, DXGI_DEBUG_RLO_ALL);
+		}
+	}
 }
```

### ③ `Base/DirectXCommon.h`
**消す:**
- `#include <dxgidebug.h>` と、`D3DResourceLeakChecker` の見出しと中身（23〜44 行目あたり）
- `CaptureFinalImage`・`CaptureScreen`・`CaptureTexture`・private の `CaptureResource`
- `GetBackBufferCount`・`GetRTVHandle`・`GetDSVHandle`・`GetBackBufferDesc`（どこからも呼ばれていない）
- 「描画先のテクスチャ」の見出しから `kDisplayFormat` まで（`kRenderTextureClearColor`・`CreateRenderTexture`・2つの形式）。**すぐ下の `GetRenderTargetFormat`・`SetRenderTargetFormat` は残す**
- `InitializeOffscreen` から `GetPostEffectSRV` まで
- `InitializeDepthStencil` の宣言
- 変数: `depthStencilResource_`・`dsvHeap_`、「オフスクリーン・レンダリングターゲット資源」から `srvIndexPostEffect_` まで

**足す・変える:**
```cpp
// include（GpuResource.h の次）
#include "Graphics/RenderFormats.h"
```
```cpp
	/// <summary>
	/// DirectX12 のデバイスと、それに結びついた物（コマンド・スワップチェーン・2フレーム同時の管理・SRV の枠）を持つ土台。
	/// </summary>
	/// <remarks>
	/// **「ゲームの絵をどう作るか」はここに書かない。** 描画先の絵は SceneRenderTargets、PNG への書き出しは TextureCapture。
	/// 絵の作り方を変えたときにここも変わるなら、置き場所が違う。
	/// </remarks>
	class DirectXCommon {
```
```cpp
		// GetSrvHeap の前
		/// <summary>今描いている画面の絵（バックバッファ）。PreDraw と PostDraw の間に、画面を PNG に書くとき</summary>
		GpuResource& GetBackBuffer() { return backBuffers_[swapChain_->GetCurrentBackBufferIndex()]; }
```
```cpp
		// GetRenderTargetFormat の前の見出し
		// --- 今の描画先の形式 ---
```
```cpp
		/// <summary>0 は ImGui のフォント用に予約（ImGuiManager.cpp）</summary>
		static constexpr uint32_t kReservedSrvCount = 1;
```
見出し「デバイスが落ちたとき・絵の書き出し」は「デバイスが落ちたとき」に。

### ④ `Base/DirectXCommon.cpp`
**消す:**
- include の `<filesystem>`・`<cstring>`・`<cstdio>`・`DirectXTex.h`
- `Initialize` の中の `InitializeDepthStencil();` と、最後の「描画先のテクスチャ」（`InitializeOffscreen`・`InitializePostEffect` の呼び出し）
- 見出し「描画先のテクスチャ（オフスクリーン・ポストエフェクト）」のまとまり全部（`CreateRenderTexture` 〜 `PostDrawToPostEffect`）
- `InitializeDepthStencil` の中身
- 見出し「絵を PNG に書き出す」のまとまり全部
- `ResizeBuffers` の中の ⑤（深度）と ⑥（2枚の絵）。残る ⑦ は番号を ⑤ に

**`PreDraw` を変える**（深度をつながない・消さない）:
```cpp
		// 2. 画面（バックバッファ）を描画先にする。仕上げた絵を写して ImGui を重ねるだけなので、深度は使わない
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
		rtvHandle.ptr += backBufferIndex * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		commandList_->OMSetRenderTargets(1, &rtvHandle, false, nullptr);
		renderTargetFormat_ = kDisplayFormat;

		// 3. 画面を消す（深い青っぽい色）
		constexpr std::array clearColor = { 0.1f, 0.25f, 0.5f, 1.0f };
		commandList_->ClearRenderTargetView(rtvHandle, clearColor.data(), 0, nullptr);
```

### ⑤ `Debug/ImGuiManager.cpp`（深度なしに合わせる）
```diff
@@ 今の 166 行目あたり
 		initInfo.NumFramesInFlight = 2;                              // ダブルバッファリング構成
-		initInfo.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;             // バックバッファのレンダーターゲット形式に一致
-		initInfo.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;          // PreDrawでバインドされる深度バッファの形式に一致
+		initInfo.RTVFormat = kDisplayFormat;                         // バックバッファの形式に一致
+		initInfo.DSVFormat = DXGI_FORMAT_UNKNOWN;                    // 画面へ写すときは深度を使わない（PreDraw）
 		initInfo.SrvDescriptorHeap = dxCommon_->GetSrvHeap();        // エンジン側で一括管理しているメインSRVヒープ
```
ここを忘れると、ImGui の PSO は深度ありのまま、つないだ深度は無し、と食い違う。

---

## 3. 使っている所を直す

### ① 形式の名前（機械的に）
`DirectXCommon::kSceneColorFormat` → `kSceneColorFormat`、`DirectXCommon::kDisplayFormat` → `kDisplayFormat`。Git Bash で、リポジトリの直下から:
```bash
git grep -lE 'DirectXCommon::k(SceneColor|Display)Format' -- project docs/design | xargs sed -b -i -E 's/DirectXCommon::(kSceneColorFormat|kDisplayFormat)/\1/g'
```
`-b` は改行（CRLF）を変えないため。対象は `PrimitiveDrawer.cpp`・`GraphicsPipeline.cpp`・`HdrPostProcess`・`SkyEnvironment.cpp`・2つのプレビューと `docs/design/rendering.md`。

続けて、`3D/PrimitiveDrawer.cpp:337` と `Graphics/GraphicsPipeline.cpp:368` の `DXGI_FORMAT_D24_UNORM_S8_UINT` を `kDepthFormat` に。
（どちらも `DirectXCommon.h` 経由で `RenderFormats.h` が入る）

### ② `Framework/EngineContext.h`
```diff
@@ 今の 9 行目あたり
 	class DirectXCommon;
+	class SceneRenderTargets;
 	class FrameTimer;
@@ 今の 43 行目あたり
 		DirectXCommon& Gpu() const;
+		SceneRenderTargets& SceneTargets() const;
 		FrameTimer& Time() const;
```

### ③ `Framework/EngineContext.cpp`（表は `DirectX` の次の行）
```diff
@@ 今の 6 行目あたり
 #include "Base/GpuCheck.h"
+#include "Graphics/SceneRenderTargets.h"
 
@@ 今の 40 行目あたり
 			[] { DirectXCommon::GetInstance()->Finalize(); DirectXCommon::Destroy(); } });
+		// ゲームの絵と仕上げた絵。GPU の物なので DirectX の後に作り、先に壊す
+		t.push_back({ "SceneRenderTargets",
+			[] {
+				DirectXCommon* dx = DirectXCommon::GetInstance();
+				SceneRenderTargets::GetInstance()->Initialize(dx->GetWidth(), dx->GetHeight());
+			},
+			[] { SceneRenderTargets::GetInstance()->Finalize(); } });
 		// ウィンドウ（モニタのリフレッシュレートを測る）と DirectX（同期間隔を渡す）の後
@@ 今の 126 行目あたり
 
+	// ===== ゲームの絵と仕上げた絵 =====
+	SceneRenderTargets& EngineContext::SceneTargets() const { return *SceneRenderTargets::GetInstance(); }
+
 	// ===== 時間 =====
```

表の順番が大事。`DirectX` より後に作り、先に壊れる。先に壊れないと、デバイスが消えた後に GPU の物が残る。

### ④ `Framework/Application.cpp`
```diff
@@ 今の 10 行目あたり
 #include "Debug/RemoteConsole.h"
+#include "Base/GpuCheck.h"
 #include "Framework/EngineCommands.h"
+#include "Framework/EngineContext.h"
 #include "Framework/LaunchOptions.h"
 #include "Framework/TestRunner.h"
+#include "Graphics/SceneRenderTargets.h"
+#include "Graphics/TextureCapture.h"
 #include "Debug/HelpMenu.h"
@@ 今の 235 行目あたり
 		DirectXCommon* dxCommon = DirectXCommon::GetInstance();
+		SceneRenderTargets& sceneTargets = EngineContext::Get().SceneTargets();
 		WinApp* winApp = WinApp::GetInstance();
@@ 今の 304 行目あたり
 					winApp->GetPendingHeight());
+				sceneTargets.Resize(dxCommon->GetWidth(), dxCommon->GetHeight());
 				winApp->ClearSizeDirty();
@@ 今の 427 行目あたり
 					const ImVec2 imageMax = ImGui::GetItemRectMax();
-					ImTextureID texId = (ImTextureID)dxCommon->GetPostEffectSRV().ptr;
+					ImTextureID texId = (ImTextureID)sceneTargets.GetFinalSrv().ptr;
 					ImGui::GetWindowDrawList()->AddImage(texId, imageMin, imageMax);
@@ 今の 475 行目あたり
 			// ① ゲームの絵をRenderTextureへ
-			dxCommon->PreDrawToOffscreen();
+			sceneTargets.BeginScene();
 			game->Draw();
@@ 今の 481 行目あたり
 			PrimitiveDrawer::GetInstance()->Reset();
-			dxCommon->PostDrawToOffscreen();
+			sceneTargets.EndScene();
 
@@ 今の 485 行目あたり
 			//    その上に画面の 2D（UI・場面の切り替え）を描く。トーンマップの後なので、UI の色は丸められない
-			HdrPostProcess::GetInstance()->Resolve(PostEffect::GetInstance()->GetEffect() == PostEffectType::kGrayscale);
+			HdrPostProcess::GetInstance()->Resolve(sceneTargets, PostEffect::GetInstance()->GetEffect() == PostEffectType::kGrayscale);
 			game->DrawUI();
-			dxCommon->PostDrawToPostEffect();
+			sceneTargets.EndFinal();
 
@@ 今の 492 行目あたり
 				std::string error;
-				if (dxCommon->CaptureFinalImage(options.screenshot, error)) {
+				if (SaveTextureToPng(sceneTargets.GetFinalImage(), options.screenshot, error)) {
 					Log("[Smoke] screenshot: " + ConvertString(options.screenshot) + "\n");
@@ 今の 502 行目あたり
 			dxCommon->PreDraw();
-			PostEffect::GetInstance()->Draw(PostEffectType::kNone, dxCommon->GetPostEffectSRV());
+			PostEffect::GetInstance()->Draw(PostEffectType::kNone, sceneTargets.GetFinalSrv());
 			imGuiManager->Draw();
```

大きさの変更は **デバイス → 描画先** の順。`ResizeBuffers` は「同じ大きさ・0 以下」なら何もせずに戻るので、描画先にはウィンドウの値ではなく、デバイスが実際に持っている大きさを渡す。

### ⑤ `Graphics/HdrPostProcess.h`
```diff
@@ 今の 11 行目あたり
 
+	class SceneRenderTargets;
+
 	//=============================================================================
@@ 今の 67 行目あたり
 	/// <remarks>
-	/// - ゲームの絵は `DirectXCommon::kSceneColorFormat`（16bit の小数）で、1 を超える明るさを持てる。
+	/// - ゲームの絵は `kSceneColorFormat`（16bit の小数）で、1 を超える明るさを持てる。
 	///   画面に出す前にここで1回だけ丸める（物ごと・空ごとに丸めると、明るさの基準がそろわない）。
@@ 今の 99 行目あたり
 		/// </summary>
+		/// <param name="targets">読む絵（ゲームの絵）と描く絵（仕上げた絵）の持ち主</param>
 		/// <param name="grayscale">白黒にする（デバッグの PostEffect パネルの Grayscale）</param>
-		void Resolve(bool grayscale);
+		void Resolve(SceneRenderTargets& targets, bool grayscale);
 
```

### ⑥ `Graphics/HdrPostProcess.cpp`（① の置き換えのほかに）
```diff
@@ 今の 9 行目あたり
 #include "Graphics/GraphicsPipeline.h"
+#include "Graphics/RenderFormats.h"
+#include "Graphics/SceneRenderTargets.h"
 
@@ 今の 352 行目あたり
 	// ===== ゲームの絵を画面の絵へ仕上げる =====
-	void HdrPostProcess::Resolve(bool grayscale) {
-		DirectXCommon* dx = DirectXCommon::GetInstance();
+	void HdrPostProcess::Resolve(SceneRenderTargets& targets, bool grayscale) {
 		const HdrSettings settings = settings_;
@@ 今の 358 行目あたり
 		float bloomIntensity = 0.0f;
-		const D3D12_GPU_DESCRIPTOR_HANDLE bloom = BuildBloom(settings, dx->GetSurfaceSRV(), dx->GetWidth(), dx->GetHeight(), bloomIntensity);
+		const D3D12_GPU_DESCRIPTOR_HANDLE bloom = BuildBloom(settings, targets.GetSceneSrv(), targets.GetWidth(), targets.GetHeight(), bloomIntensity);
 
-		// --- トーンマップ: 画面の絵へ（PreDrawToPostEffect で描画先・画面いっぱいのビューポートに戻る） ---
-		dx->PreDrawToPostEffect();
-		DrawTonemap(settings, dx->GetSurfaceSRV(), bloom, bloomIntensity, grayscale,
-			static_cast<float>(dx->GetWidth()) / static_cast<float>((std::max)(dx->GetHeight(), 1)));
+		// --- トーンマップ: 画面の絵へ（BeginFinal で描画先・画面いっぱいのビューポートに戻る） ---
+		targets.BeginFinal();
+		DrawTonemap(settings, targets.GetSceneSrv(), bloom, bloomIntensity, grayscale,
+			static_cast<float>(targets.GetWidth()) / static_cast<float>((std::max)(targets.GetHeight(), 1)));
 	}
```

### ⑦ `Framework/EngineCommands.cpp`
```diff
@@ 今の 9 行目あたり
 #include "Debug/RemoteConsole.h"
+#include "Framework/EngineContext.h"
+#include "Graphics/SceneRenderTargets.h"
+#include "Graphics/TextureCapture.h"
 #include "Graphics/TextureManager.h"
@@ 今の 152 行目あたり
 		for (auto& call : calls) { call(); }
-		RunCaptures(g_captures, [](const std::wstring& path, std::string& error) { return DirectXCommon::GetInstance()->CaptureFinalImage(path, error); });
+		RunCaptures(g_captures, [](const std::wstring& path, std::string& error) { return SaveTextureToPng(EngineContext::Get().SceneTargets().GetFinalImage(), path, error); });
 	}
@@ 今の 157 行目あたり
 	void BeforePresent() {
-		RunCaptures(g_screenCaptures, [](const std::wstring& path, std::string& error) { return DirectXCommon::GetInstance()->CaptureScreen(path, error); });
+		RunCaptures(g_screenCaptures, [](const std::wstring& path, std::string& error) { return SaveTextureToPng(EngineContext::Get().Gpu().GetBackBuffer(), path, error); });
 	}
```

### ⑧ 描画先をゲームの絵に戻す所（3つ）
`Framework/DataDrivenGame.cpp`
```diff
@@ 今の 14 行目あたり
 #include "Debug/CommandPalette.h"
-#include "Base/DirectXCommon.h"
+#include "Framework/EngineContext.h"
+#include "Graphics/SceneRenderTargets.h"
 #include "Scripting/ScriptFiles.h"
@@ 今の 134 行目あたり
 			effectEditor_->Draw();
-			DirectXCommon::GetInstance()->BindOffscreen();
+			EngineContext::Get().SceneTargets().BindScene();
 		}
```
`ECS/EcsScene.cpp`
```diff
@@ 今の 15 行目あたり
 #include "Base/Logger.h"
+#include "Framework/EngineContext.h"
 #include "Framework/LaunchOptions.h"
+#include "Graphics/SceneRenderTargets.h"
 
@@ 今の 271 行目あたり
 		}
-		if (editor_.RenderUIPreview(world_, ui)) { DirectXCommon::GetInstance()->BindOffscreen(); }
+		if (editor_.RenderUIPreview(world_, ui)) { EngineContext::Get().SceneTargets().BindScene(); }
 	}
```
`ECS/Systems.cpp`
```diff
@@ 今の 27 行目あたり
 #include "Base/Logger.h"
+#include "Framework/EngineContext.h"
 #include "Graphics/GraphicsPipeline.h"
@@ 今の 32 行目あたり
 #include "Graphics/RenderQueue.h"
+#include "Graphics/SceneRenderTargets.h"
 #include "Graphics/TextureManager.h"
@@ 今の 774 行目あたり
 			// 映り込み用に、空を立方体の絵に焼く（空の値が変わったときだけ）。焼くと描画先が変わるので戻す
-			if (gpu_->environment.Update(p)) { dx->BindOffscreen(); }
+			if (gpu_->environment.Update(p)) { EngineContext::Get().SceneTargets().BindScene(); }
 
```
`Graphics/SkyEnvironment.h`・`EffectPreview.h`・`UIPreview.h` のコメントの `DirectXCommon::BindOffscreen` も `SceneRenderTargets::BindScene` に。

### ⑨ `ECS/Effects/EffectPreview.h`
```diff
@@ 今の 1 行目あたり
 #pragma once
-#include <cstdint>
 #include <string>
@@ 今の 6 行目あたり
 #include <d3d12.h>
-#include <wrl.h>
 
-#include "Graphics/GpuResource.h"
 #include "Graphics/HdrPostProcess.h"
+#include "Graphics/RenderTexture.h"
 #include "Math/MyMath.h"
@@ 今の 24 行目あたり
 	/// - 仕上げは自分の HdrPostProcess で（ブルームの縮小した絵はプレビュー用に別に持つ）。
-	/// - **ゲームの描画の途中（Draw）で呼ぶ。描画先とビューポートが変わるので、呼んだ側が戻す**（`DirectXCommon::BindOffscreen`）。
+	/// - **ゲームの描画の途中（Draw）で呼ぶ。描画先とビューポートが変わるので、呼んだ側が戻す**（`SceneRenderTargets::BindScene`）。
 	/// - 大きさが変わったら作り直す（前の物は GPU が使い終わってから捨てる）。
@@ 今の 51 行目あたり
 		/// <summary>仕上げた絵（ImGui::Image に渡す）。まだ一度も描いていなければ ptr が 0</summary>
-		D3D12_GPU_DESCRIPTOR_HANDLE GetImage() const;
+		D3D12_GPU_DESCRIPTOR_HANDLE GetImage() const { return display_.GetSrv(); }
 		int GetSize() const { return size_; }
@@ 今の 60 行目あたり
 	private:
-		// --- 描画先を作る・捨てる ---
+		/// <summary>大きさに合った描画先を用意する（前の物は GPU が使い終わってから捨てる）</summary>
 		void Ensure(int size);
-		void Release();
 
 		// --- 持っている物 ---
-		GpuResource color_;
-		GpuResource depth_;
-		GpuResource display_;
-		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
-		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
-		uint32_t colorSrv_ = UINT32_MAX;
-		uint32_t displaySrv_ = UINT32_MAX;
+		RenderTexture color_;   // HDR の絵
+		DepthTexture depth_;
+		RenderTexture display_; // 仕上げた絵（ImGui に出す）
 		int size_ = 0;
```

### ⑩ `ECS/Effects/EffectPreview.cpp`
- include: `Base/GpuCheck.h` を消し、`Graphics/TextureCapture.h` を足す。
- 無名の名前空間の `kDepthFormat` と `CreateTarget` を消す。**`kDepthFormat` を残すと、`RenderFormats.h` の同じ名前とぶつかってビルドが通らない。**
- `Release` と `GetImage` の中身を消す。壊す所と `Ensure`・`Capture` はこうなる:
```cpp
	// ===== 壊す（描画先は RenderTexture が、GPU が使い終わってから捨てる） =====
	EffectPreview::~EffectPreview() = default;

	// ===== 大きさに合った描画先を用意する =====
	void EffectPreview::Ensure(int size) {
		if (size_ == size && color_) { return; }
		color_.Create(size, size, kSceneColorFormat, kClearColor);
		depth_.Create(size, size);
		display_.Create(size, size, kDisplayFormat, kClearColor);
		size_ = size;
	}
```
```cpp
		return SaveTextureToPng(display_.GetResource(), path, error);
```
- `Render` の「HDR の絵と深さへ描く」（`BarrierBatch barriers;` 〜 `RSSetScissorRects`）を1行に:
```cpp
		// --- HDR の絵と深さへ描く ---
		color_.BeginDraw(&depth_);
```
- `Render` の「仕上げ」:
```cpp
		// --- 仕上げ: ゲームと同じ決まり（PostProcess の既定）で、画面の形式の絵へ ---
		color_.EndDraw();
		HdrSettings settings;
		settings.tonemap = HdrSettings::Tonemap::kAces;
		settings.encodeSrgb = true;
		settings.bloom = true;
		// パイプラインは a（不透明度）を書かない（RGB だけ）。BeginDraw が a = 1 の色で消すので、ImGui に出しても透けない
		display_.BeginDraw();
		post_.ResolveTo(settings, color_.GetSrv(), size, size, display_.GetRtv(), size, size);
		display_.EndDraw();
```

### ⑪ `ECS/UI/UIPreview.h`
```diff
@@ 今の 5 行目あたり
 #include <d3d12.h>
-#include <wrl.h>
 
-#include "Graphics/GpuResource.h"
+#include "Graphics/RenderTexture.h"
 #include "Math/MyMath.h"
@@ 今の 23 行目あたり
 	/// - 背景は単色か、ゲームの絵（前のフレームの最後の絵）。キャンバス（基準の 1920x1080 の枠）の外は暗い色。
-	/// - **ゲームの描画の途中（Draw）で呼ぶ。描画先が変わるので、呼んだ側が戻す**（`DirectXCommon::BindOffscreen`）。EffectPreview と同じ。
+	/// - **ゲームの描画の途中（Draw）で呼ぶ。描画先が変わるので、呼んだ側が戻す**（`SceneRenderTargets::BindScene`）。EffectPreview と同じ。
 	/// docs/design/ui_editor.md の「② UI パネル」。
@@ 今の 53 行目あたり
 		/// <summary>描いた絵（ImGui::Image に渡す）。まだなら ptr が 0</summary>
-		D3D12_GPU_DESCRIPTOR_HANDLE GetImage() const;
-		int GetWidth() const { return width_; }
-		int GetHeight() const { return height_; }
+		D3D12_GPU_DESCRIPTOR_HANDLE GetImage() const { return target_.GetSrv(); }
+		int GetWidth() const { return target_.GetWidth(); }
+		int GetHeight() const { return target_.GetHeight(); }
 
@@ 今の 61 行目あたり
 	private:
-		// --- 描き先 ---
-		void Ensure(int width, int height);
-		void Release();
-
-		GpuResource target_;
-		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
-		uint32_t srv_ = UINT32_MAX;
-		int width_ = 0;
-		int height_ = 0;
+		// --- 持っている物 ---
+		RenderTexture target_;
 		/// <summary>背景（単色の四角とゲームの絵）を描く Sprite</summary>
```

### ⑫ `ECS/UI/UIPreview.cpp`
- include: `<cstring>` と `Base/GpuCheck.h` を消し、`Framework/EngineContext.h`・`Graphics/SceneRenderTargets.h`・`Graphics/TextureCapture.h` を足す。
- `Release`・`Ensure`・`GetImage` の中身と、デストラクタの `Release();` を消す（`background_` の `DeferDelete` は残す）。
- `Render` の頭（`Ensure` 〜 `RSSetScissorRects`）:
```cpp
		if (target_.GetWidth() != width || target_.GetHeight() != height) { target_.Create(width, height, kDisplayFormat, kClearColor); }

		// --- 描き先を切り替えて消す ---
		// パイプラインは a を書かない。不透明の色（kClearColor）で消しておく（ImGui に出したとき透けないように）
		target_.BeginDraw();
```
- `Render` のゲームの絵を敷く所:
```cpp
			const SceneRenderTargets& scene = EngineContext::Get().SceneTargets();
			const float gameAspect = static_cast<float>(scene.GetWidth()) / (std::max)(1.0f, static_cast<float>(scene.GetHeight()));
```
```cpp
			back.DrawSrv(scene.GetFinalSrv());
```
- `Render` の最後の `barriers.Transition` と `barriers.Flush` を `target_.EndDraw();` に。
- `Capture` は `return SaveTextureToPng(target_.GetResource(), path, error);` に。

### ⑬ 文書
- `docs/design/graphics.md`: 「8. `GraphicsDevice` が持つ物・持たない物」を足す（上の「分ける基準」の1文と、`RenderTexture` / `SceneRenderTargets` / `SaveTextureToPng` の行き先の表）。
- `docs/design/rendering.md`: 「1フレームの流れ」に、① が `BeginScene` 〜 `EndScene`、②③ が `BeginFinal` 〜 `EndFinal` と書き足す。
- `project/EwanEngine/Graphics/CLAUDE.md`: 「自分の描画先を ImGui に出す」に「描画先は `RenderTexture` で作る（自分で `CreateCommittedResource` しない）」を足す。「絵の取り込み」は `SaveTextureToPng` の話に直す。
- 手引き（`docs/guide/`）は直さない。ゲームを作る人の使い方は変わらない。

**ここでビルドと確認**（下の「確かめ方」）。

---

## 4. 名前を変える
Git Bash で、リポジトリの直下から。

```bash
git mv project/EwanEngine/Base/DirectXCommon.h project/EwanEngine/Base/GraphicsDevice.h
git mv project/EwanEngine/Base/DirectXCommon.cpp project/EwanEngine/Base/GraphicsDevice.cpp
```
```bash
git grep -lE 'DirectXCommon|[dD]xCommon' -- project docs/design docs/study docs/impl/editor_theme_material.md ':!project/externals' | xargs sed -b -i -e 's/\bDirectXCommon\b/GraphicsDevice/g' -e 's/\bg_srvAllocDxCommon\b/g_srvAllocDevice/g' -e 's/\bdxCommon_\b/graphicsDevice_/g' -e 's/\bdxCommon\b/graphicsDevice/g'
```
残りが無いことを見る（何も出なければよい）:
```bash
git grep -nE 'DirectXCommon|[dD]xCommon' -- project docs/design docs/study ':!project/externals'
```

- `.vcxproj` と `.filters`、Convoy、ソリューションに入っていない ThrustLimit にも効く。
- PowerShell の置き換えは使わない（BOM の有無と改行がファイルごとに違い、文字化けや全行の差分になる）。
- `editor_theme_material.md` も入れるのは、まだ入れていない手順書で、貼るコードに include があるため。ほかの手順書は記録なのでそのまま。
- ローカル変数の `dx` は変えない（DirectX の略としてそのまま読める）。
- `EngineContext` の表の `"DirectX"` と `EngineContext::Gpu()` もそのまま。
- `docs/history.md` に1行足す。直下の CLAUDE.md に `DirectXCommon` の名前は無いので直さない。

---

## 確かめ方
1. **ビルド**: `project\DirectXGameCG.slnx` 全体を Debug・Development・Release で（Convoy も `GraphicsDevice` を使う）。
2. **自動テスト**: `EwanEditor.exe -game Sandbox -test resources/tests` の終了コード 0。
3. **起動テスト**: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png` の終了コード 0 と、絵。
4. **窓口**（Debug。普通の窓で開く。最小化していると ImGui が描かれず、エディタの絵にパネルが写らない）:
   - `screenshot` が始める前と同じ絵。
   - `stats` の `srvInUse` が**始める前より 2 多い**（予約の枠だった2枚の絵を数えるようになるため。漏れではない）。
   - `screenshot {"editor": true}` でパネルが崩れていない。UI パネル（背景を「ゲームの絵」に）と Effect Editor のプレビューが出る。
5. **大きさの変更**: ウィンドウを何度か伸び縮みさせ、F11 でも切り替える。絵が追従し、`srvInUse` が増え続けない。
6. **Visual Studio から F5**: D3D12 の警告で止まらない。終わった後、出力ウィンドウのリークの報告が始める前より増えていない。

### 手順書を作ったときに確かめたこと（リポジトリの外の写しで）
- 1〜3 を入れた形: Debug のビルド・自動テスト（67 本）・起動テストが通った。今の exe と撮り比べたゲームの絵は、1画素も違わなかった。`srvInUse` は 27 → 29。エディタのパネル・UI パネルのゲームの絵・Effect Editor のプレビューも出た。起動時の最大化（大きさの変更1回）も通っている。
- 4 まで入れた形: ソリューション全体のビルドが Debug・Development・Release で通った（テストは流していない）。
- **確かめていない**: 上の 5（繰り返しの大きさの変更と F11）と 6（デバッガを付けたときの D3D12 の警告とリークの報告）。入れるときに必ず見る。

### 入れたときに確かめたこと（2026-12-25。リポジトリで）
- ソリューション全体のビルド: Debug・Development・Release とも通った（警告・エラーなし）。
- 自動テスト（Debug・Development）: 67 本のうち 66 本が通った。落ちたのは `shooter_damage_text` の step 11（ゲージの x が 1263.6 のはずが 1240.8）だけで、**変更前の exe でも同じ値で落ちる**ので今回の変更とは関係ない（2026-12-15 の写しでは通っていた。窓の大きさなど、今の環境に左右されていそう）。
- 起動テスト（Debug・Development）: 問題 0。同じ Sandbox で撮った絵は、変更前の exe の絵とバイト単位で同じだった（変更前の exe 同士でも起動ごとに絵が少しぶれるので、2回撮って片方と一致）。
- 上の 5（大きさの変更）: 窓口の命令が無いので、Win32 の `SetWindowPos` / `ShowWindow` で窓を 36 回伸び縮みさせ、最大化・最小化・戻すも通した（キーは送っていない）。3周しても `srvInUse` は増え続けず（1周目だけ、字の大きさごとのフォントのテクスチャが増える。変更前の exe も同じ）、問題 0、絵も追従した。F11 は試していない（キーを送ることになるため）。
- **まだ確かめていない**: 上の 6（Visual Studio から F5 で、D3D12 の警告とリークの報告）。
