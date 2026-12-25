#include "UIPreview.h"

#include <algorithm>
#include <array>

#include "UISystem.h"
#include "UILayout.h"
#include "2D/Sprite.h"
#include "Base/AssetPath.h"
#include "Base/GraphicsDevice.h"
#include "Framework/EngineContext.h"
#include "Graphics/SceneRenderTargets.h"
#include "Graphics/TextureCapture.h"
#include "Graphics/TextureManager.h"

using MyMath::Vector2;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 定数
		//=============================================================================


		/// <summary>キャンバスの外の色</summary>
		constexpr std::array<float, 4> kClearColor = { 0.07f, 0.07f, 0.08f, 1.0f };
	}

	//=============================================================================
	// 作る・壊す・描き先
	//=============================================================================


	// ===== 作る =====
	UIPreview::UIPreview() = default;

	// ===== 壊す（GPU の物は GPU が読み終えてから捨てる） =====
	UIPreview::~UIPreview() {
		if (background_) { GraphicsDevice::GetInstance()->DeferDelete(std::move(background_)); }
	}

	//=============================================================================
	// 描く
	//=============================================================================


	// ===== 背景と UI を描き先に描く =====
	void UIPreview::Render(UISystem* ui, World& world, const Params& params) {
		const int width = (std::clamp)(params.width, 16, 4096);
		const int height = (std::clamp)(params.height, 16, 4096);
		if (target_.GetWidth() != width || target_.GetHeight() != height) { target_.Create(width, height, kDisplayFormat, kClearColor); }

		// --- 描き先を切り替えて消す ---
		// パイプラインは a を書かない。不透明の色（kClearColor）で消しておく（ImGui に出したとき透けないように）
		target_.BeginDraw();

		Sprite::SetTargetSize(static_cast<float>(width), static_cast<float>(height));
		Sprite::PreDraw();

		// --- キャンバス（根の四角）に背景を敷く ---
		if (!background_) {
			whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			background_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
		}
		Sprite& back = *background_;
		back.SetAnchorPoint({ 0.0f, 0.0f });
		back.SetPosition(params.origin);
		back.SetSize({ params.rootWidth * params.scale, UILayout::kReferenceHeight * params.scale });
		back.SetTexBase({ 0.0f, 0.0f });
		back.SetTexSize({ 1.0f, 1.0f });
		if (params.background == Background::Game) {
			// ゲームの最後の絵（前のフレーム。今は ImGui が読む形になっている）を敷く。縦横比が違えば真ん中を切り抜く（潰さない）
			const SceneRenderTargets& scene = EngineContext::Get().SceneTargets();
			const float gameAspect = static_cast<float>(scene.GetWidth()) / (std::max)(1.0f, static_cast<float>(scene.GetHeight()));
			const float canvasAspect = params.rootWidth / UILayout::kReferenceHeight;
			if (canvasAspect < gameAspect) {
				const float u = canvasAspect / gameAspect;
				back.SetTexBase({ (1.0f - u) * 0.5f, 0.0f });
				back.SetTexSize({ u, 1.0f });
			} else {
				const float v = gameAspect / canvasAspect;
				back.SetTexBase({ 0.0f, (1.0f - v) * 0.5f });
				back.SetTexSize({ 1.0f, v });
			}
			back.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
			back.Update();
			back.DrawSrv(scene.GetFinalSrv());
		} else {
			back.SetColor(params.color);
			back.Update();
			back.Draw(whiteTexture_);
		}

		// --- UI（ゲームと同じ DrawTo） ---
		if (ui) { ui->DrawTo(world, { params.origin, params.scale, params.rootWidth }); }

		// --- 終える（描く形 → ImGui が読む形） ---
		Sprite::PostDraw();
		Sprite::SetTargetSize(0.0f, 0.0f);
		target_.EndDraw();
	}

	//=============================================================================
	// 描いた絵を渡す
	//=============================================================================


	// ===== 描いた絵を PNG に書く =====
	bool UIPreview::Capture(const std::wstring& path, std::string& error) {
		if (!target_) { error = "the UI panel has not been drawn yet"; return false; }
		return SaveTextureToPng(target_.GetResource(), path, error);
	}
}
