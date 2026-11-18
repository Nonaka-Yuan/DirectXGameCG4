#pragma once
#include <memory>
#include <string>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/GpuResource.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	class World;
	class UISystem;
	class Sprite;

	/// <summary>
	/// エディタの UI パネルの絵。自分の描き先（画面の形式の絵）に、背景と UI だけを描いて、ImGui に出せる絵にする。
	/// </summary>
	/// <remarks>
	/// - 描くのは**ゲームと同じ UISystem::DrawTo**（同じ Sprite と Text）。見た目がゲームと食い違わない。
	/// - パネルの大きさの絵に、拡大と移動（origin・scale）を掛けて描く。字は拡大した大きさのフォントで描き直すので、にじまない。
	/// - 背景は単色か、ゲームの絵（前のフレームの最後の絵）。キャンバス（基準の 1920x1080 の枠）の外は暗い色。
	/// - **ゲームの描画の途中（Draw）で呼ぶ。描画先が変わるので、呼んだ側が戻す**（`DirectXCommon::BindOffscreen`）。EffectPreview と同じ。
	/// docs/design/ui_editor.md の「② UI パネル」。
	/// </remarks>
	class UIPreview {
	public:
		enum class Background { Color, Game };

		struct Params {
			int width = 0;
			int height = 0;
			/// <summary>基準の画素 → 絵の画素（origin + 基準 × scale）</summary>
			MyMath::Vector2 origin = { 0.0f, 0.0f };
			float scale = 1.0f;
			/// <summary>根（画面）の横幅（基準の画素）。縦横比の切り替え</summary>
			float rootWidth = 1920.0f;
			Background background = Background::Color;
			MyMath::Vector4 color = { 0.18f, 0.2f, 0.24f, 1.0f };
		};

		// --- 作る・壊す ---
		UIPreview();
		~UIPreview();
		UIPreview(const UIPreview&) = delete;
		UIPreview& operator=(const UIPreview&) = delete;

		// --- 描く・描いた絵 ---
		/// <summary>描く。ui が null なら背景だけ（シーンに UI システムが無い）</summary>
		void Render(UISystem* ui, World& world, const Params& params);

		/// <summary>描いた絵（ImGui::Image に渡す）。まだなら ptr が 0</summary>
		D3D12_GPU_DESCRIPTOR_HANDLE GetImage() const;
		int GetWidth() const { return width_; }
		int GetHeight() const { return height_; }

		/// <summary>描いた絵を PNG に書く（窓口の ui.view の capture）。フレームの絵ができた後で呼ぶ</summary>
		bool Capture(const std::wstring& path, std::string& error);

	private:
		// --- 描き先 ---
		void Ensure(int width, int height);
		void Release();

		GpuResource target_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
		uint32_t srv_ = UINT32_MAX;
		int width_ = 0;
		int height_ = 0;
		/// <summary>背景（単色の四角とゲームの絵）を描く Sprite</summary>
		std::unique_ptr<Sprite> background_;
		uint32_t whiteTexture_ = 0;
	};
}
