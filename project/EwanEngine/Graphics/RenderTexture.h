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
